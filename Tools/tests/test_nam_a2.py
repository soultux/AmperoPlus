import json
import math
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "Tools"
EFFECTS_DIR = REPO_ROOT / "Components" / "Effects"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import nam_tool  # noqa: E402


C_HARNESS = r'''
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nam_a2_engine.h"

static NamA2SdramArena_t g_sdram;
static NamA2DtcmArena_t  g_dtcm;

int main(int argc, char **argv)
{
    NamA2Engine_t eng;
    FILE *f;
    uint8_t *blob;
    long fsize;
    int rc;

    if (argc < 4)
    {
        fprintf(stderr, "usage: %s <model.nama2> <in.f32> <out.f32> [use_knobs]\n", argv[0]);
        return 2;
    }

    assert(sizeof(NamA2LayerArrayDesc_t) == 188U);
    assert(sizeof(NamA2Header_t) == NAM_A2_HEADER_SIZE);

    rc = nam_a2_engine_bind(&eng, &g_sdram, (uint32_t)sizeof(g_sdram),
                            &g_dtcm, (uint32_t)sizeof(g_dtcm));
    assert(rc == 0);

    f = fopen(argv[1], "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    blob = (uint8_t *)malloc((size_t)fsize);
    assert(blob != NULL);
    assert(fread(blob, 1, (size_t)fsize, f) == (size_t)fsize);
    fclose(f);

    /* Verify CRC corruption is rejected */
    blob[fsize - 1] ^= 0xFFU;
    rc = nam_a2_engine_load(&eng, blob, (uint32_t)fsize);
    assert(rc == -6);
    blob[fsize - 1] ^= 0xFFU;

    /* Verify clean load succeeds */
    rc = nam_a2_engine_load(&eng, blob, (uint32_t)fsize);
    if (rc != 0)
    {
        fprintf(stderr, "nam_a2_engine_load failed: %d\n", rc);
        free(blob);
        return 3;
    }

    /* Read input float32 waveform */
    f = fopen(argv[2], "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long in_bytes = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint32_t n_samples = (uint32_t)(in_bytes / (long)sizeof(float));
    float *in_buf = (float *)malloc((size_t)in_bytes);
    float *out_buf = (float *)malloc((size_t)in_bytes);
    assert(in_buf != NULL && out_buf != NULL);
    assert(fread(in_buf, sizeof(float), n_samples, f) == n_samples);
    fclose(f);

    /* Process in 64-sample audio frames just like MainDSP */
    const uint16_t neutral_knobs[6] = {50, 67, 50, 50, 50, 0};
    const uint16_t *knobs = (argc >= 5 && atoi(argv[4]) != 0) ? neutral_knobs : NULL;
    uint32_t pos = 0;
    while (pos < n_samples)
    {
        uint32_t blk = (n_samples - pos > 64U) ? 64U : (n_samples - pos);
        nam_a2_engine_process_mono(&eng, in_buf + pos, out_buf + pos, blk, knobs);
        pos += blk;
    }

    /* Sanity check: no NaN or Inf */
    for (uint32_t i = 0; i < n_samples; i++)
    {
        assert(isfinite(out_buf[i]));
    }

    f = fopen(argv[3], "wb");
    assert(f != NULL);
    assert(fwrite(out_buf, sizeof(float), n_samples, f) == n_samples);
    fclose(f);

    free(in_buf);
    free(out_buf);
    free(blob);
    return 0;
}
'''


def _make_synthetic_nam(layer_configs, seed=42, head_scale=0.15, append_head_scale=True):
    rng = random.Random(seed)
    arrays_for_count = []
    for idx, lc in enumerate(layer_configs):
        c = lc["channels"]
        n_layers = len(lc["dilations"])
        head_cfg = lc.get("head") if isinstance(lc.get("head"), dict) else None
        head_size = int(head_cfg.get("out_channels", 1)) if head_cfg else lc.get("head_size", 1 if idx == len(layer_configs) - 1 else c)
        head_kernel = int(head_cfg.get("kernel_size", 1)) if head_cfg else 1
        head_bias = bool(head_cfg.get("bias", False)) if head_cfg else bool(lc.get("head_bias", False))
        l1_cfg = lc.get("layer1x1", {"active": True})
        l1_active = bool(l1_cfg.get("active", True)) if isinstance(l1_cfg, dict) else bool(l1_cfg)
        h1_cfg = lc.get("head1x1", {"active": False})
        h1_active = bool(h1_cfg.get("active", False)) if isinstance(h1_cfg, dict) else bool(h1_cfg)
        h1_out = int(h1_cfg.get("out_channels", head_size)) if (isinstance(h1_cfg, dict) and h1_active) else 0
        ks = lc.get("kernel_sizes")
        if ks is None:
            ks = [int(lc.get("kernel_size", 3))] * n_layers
        acts = lc.get("activation", "Tanh")
        act_ids = []
        slopes = []
        for act in (acts if isinstance(acts, list) else [acts] * n_layers):
            if isinstance(act, dict):
                at = str(act.get("type", "Tanh")).lower()
                slope = float(act.get("negative_slope", 0.01))
            else:
                at = str(act).lower()
                slope = 0.01
            amap = {"tanh": 0, "hardtanh": 1, "fasttanh": 2, "relu": 3, "leakyrelu": 4,
                    "silu": 5, "swish": 5, "sigmoid": 6, "hardswish": 7, "gelu": 8, "identity": 9, "none": 9}
            act_ids.append(amap[at])
            slopes.append(slope)
        gm = lc.get("gating_mode")
        if gm is None:
            gmode = 1 if lc.get("gated", False) else 0
            gates = [gmode] * n_layers
        else:
            gl = gm if isinstance(gm, list) else [gm] * n_layers
            gates = [{"none": 0, "gated": 1, "blended": 2}[str(x).lower()] for x in gl]
        arrays_for_count.append({
            "input_size": lc.get("input_size", 1 if idx == 0 else layer_configs[idx - 1]["channels"]),
            "condition_size": lc.get("condition_size", 1),
            "channels": c,
            "bottleneck": lc.get("bottleneck", c),
            "head_size": head_size,
            "head_kernel_size": head_kernel,
            "num_layers": n_layers,
            "activation": act_ids[0],
            "gated": 1 if any(gates) else 0,
            "head_bias": 1 if head_bias else 0,
            "layer1x1_active": 1 if l1_active else 0,
            "head1x1_active": 1 if h1_active else 0,
            "groups_input": lc.get("groups_input", 1),
            "groups_input_mixin": 1,
            "head1x1_out_channels": h1_out,
            "leaky_slope": slopes[0],
            "dilations": lc["dilations"],
            "kernel_sizes": ks,
            "activations": act_ids,
            "gating_modes": gates,
            "leaky_slopes": slopes,
        })
    n_weights = nam_tool.expected_weights(arrays_for_count)
    weights = [rng.uniform(-0.25, 0.25) for _ in range(n_weights)]
    if append_head_scale:
        weights.append(head_scale)
    return {
        "version": "0.5.4",
        "architecture": "WaveNet",
        "sample_rate": 44100,
        "metadata": {"name": "Test A2 Lite"},
        "config": {
            "layers": layer_configs,
            "head_scale": head_scale,
        },
        "weights": weights,
    }


def _compute_esr(ref, test):
    err = sum((a - b) ** 2 for a, b in zip(ref, test))
    sig = sum(a ** 2 for a in ref) + 1e-12
    return err / sig


class TestNamA2(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = shutil.which("cc") or shutil.which("gcc")
        cls.tmpdir = tempfile.TemporaryDirectory()
        cls.exe = None
        if cls.cc is not None:
            harness = Path(cls.tmpdir.name) / "harness.c"
            exe = Path(cls.tmpdir.name) / "nam_a2_host_test"
            harness.write_text(C_HARNESS, encoding="utf-8")
            res = subprocess.run(
                [
                    cls.cc,
                    "-std=c99",
                    "-O2",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-DNAM_A2_HOST_TEST",
                    f"-I{EFFECTS_DIR}",
                    str(harness),
                    str(EFFECTS_DIR / "nam_a2_engine.c"),
                    "-lm",
                    "-o",
                    str(exe),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            if res.returncode != 0:
                raise RuntimeError(f"Host compile of nam_a2_engine.c failed:\n{res.stderr}")
            cls.exe = exe

    @classmethod
    def tearDownClass(cls):
        cls.tmpdir.cleanup()

    def _run_c_vs_python(self, doc, fp16=False, max_esr=1e-5, use_knobs=False, n_samples=256):
        if self.exe is None:
            self.skipTest("No host C compiler available")
        hdr, weights = nam_tool.parse_nam_json(doc)
        blob = nam_tool.pack_nama2(hdr, weights, fp16=fp16)
        hdr_unpacked, weights_unpacked = nam_tool.unpack_nama2(blob)

        # Guitar-like multi-tone test waveform (default 256 samples = 4 DSP blocks)
        samples = [
            0.35 * math.sin(2.0 * math.pi * 110.0 * n / 44100.0)
            + 0.25 * math.sin(2.0 * math.pi * 330.0 * n / 44100.0)
            + 0.15 * math.sin(2.0 * math.pi * 1240.0 * n / 44100.0)
            for n in range(n_samples)
        ]
        # Reference uses exact unpacked weights (fp32 or quantized fp16)
        ref_out = nam_tool.render_nama2(hdr_unpacked, weights_unpacked, samples)

        model_path = Path(self.tmpdir.name) / "model.nama2"
        in_path = Path(self.tmpdir.name) / "in.f32"
        out_path = Path(self.tmpdir.name) / "out.f32"
        model_path.write_bytes(blob)
        in_path.write_bytes(struct.pack(f"<{len(samples)}f", *samples))

        cmd = [str(self.exe), str(model_path), str(in_path), str(out_path), "1" if use_knobs else "0"]
        res = subprocess.run(cmd, capture_output=True, text=True, check=False)
        self.assertEqual(res.returncode, 0, f"C harness failed: {res.stderr}")

        c_out = list(struct.unpack(f"<{len(samples)}f", out_path.read_bytes()))
        esr = _compute_esr(ref_out, c_out)
        self.assertLess(esr, max_esr, f"ESR {esr:.3e} >= {max_esr:.3e}")

        # Also check fp16 quantization error against original fp32 reference
        if fp16:
            orig_ref = nam_tool.render_nama2(hdr, weights, samples)
            q_esr = _compute_esr(orig_ref, c_out)
            self.assertLess(q_esr, 1e-3, f"FP16 quantization ESR {q_esr:.3e} >= 1e-3")

    def test_wavenet_a1_standard_fp32_and_fp16(self):
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 4,
                    "channels": 8,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8, 16],
                    "activation": "Tanh",
                    "gated": False,
                    "head_bias": False,
                },
                {
                    "input_size": 8,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8],
                    "activation": "Tanh",
                    "gated": False,
                    "head_bias": True,
                },
            ],
            seed=101,
        )
        self._run_c_vs_python(doc, fp16=False, max_esr=1e-5)
        self._run_c_vs_python(doc, fp16=True, max_esr=1e-5)

    def test_wavenet_a2_lite_bottleneck_gated_leakyrelu(self):
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 4,
                    "channels": 8,
                    "bottleneck": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8, 16, 32],
                    "activation": {"type": "LeakyReLU", "negative_slope": 0.05},
                    "gated": True,
                    "head_bias": False,
                    "layer1x1": {"active": True},
                    "head1x1": {"active": False},
                    "groups_input": 2,
                },
                {
                    "input_size": 8,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 6,
                    "bottleneck": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8],
                    "activation": "SiLU",
                    "gated": False,
                    "head_bias": True,
                    "layer1x1": {"active": True},
                    "head1x1": {"active": False},
                    "groups_input": 1,
                },
            ],
            seed=202,
        )
        self._run_c_vs_python(doc, fp16=False, max_esr=1e-5)
        self._run_c_vs_python(doc, fp16=True, max_esr=1e-5)

    def test_wavenet_a2_head1x1_and_neutral_knobs(self):
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 8,
                    "bottleneck": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8, 16],
                    "activation": "HardSwish",
                    "gated": False,
                    "head_bias": False,
                    "layer1x1": {"active": True},
                    "head1x1": {"active": True},
                }
            ],
            seed=303,
            append_head_scale=False,
        )
        # Neutral knobs {50, 67, 50, 50, 50, 0} -> unity input/output gain, flat 0 dB EQ, gate off
        self._run_c_vs_python(doc, fp16=False, max_esr=1e-5, use_knobs=True)

    def test_oversized_model_rejected(self):
        # 24 channels exceeds NAM_A2_MAX_CHANNELS (16)
        bad_doc = {
            "architecture": "WaveNet",
            "config": {
                "layers": [
                    {
                        "input_size": 1,
                        "condition_size": 1,
                        "head_size": 1,
                        "channels": 24,
                        "kernel_size": 3,
                        "dilations": [1, 2, 4],
                        "activation": "Tanh",
                    }
                ]
            },
            "weights": [0.0] * 1000,
        }
        with self.assertRaises(ValueError):
            nam_tool.parse_nam_json(bad_doc)

    def test_sysex_frames_valid_7bit(self):
        frames = [
            nam_tool.build_sysex_query(3),
            nam_tool.build_sysex_begin(3, 12345),
            nam_tool.build_sysex_chunk(3, 17, bytes(range(24))),
            nam_tool.build_sysex_commit(3),
            nam_tool.build_sysex_delete(3),
        ]
        for frame in frames:
            self.assertEqual(frame[0], 0xF0)
            self.assertEqual(frame[-1], 0xF7)
            # Every MIDI data byte inside F0..F7 must be 7-bit (< 0x80)
            for b in frame[1:-1]:
                self.assertLess(b, 0x80, f"Non-7-bit byte 0x{b:02X} in SysEx frame")

        # Verify reply parser round-trip
        reply = nam_tool._build_sysex(
            nam_tool.SYSEX_CMD_SEND,
            nam_tool.ADDR_NAM_A2_UPLOAD_COMMIT,
            bytes([3, 1]),
        )
        parsed = nam_tool.parse_sysex_reply(reply)
        self.assertEqual(parsed, (nam_tool.ADDR_NAM_A2_UPLOAD_COMMIT, bytes([3, 1])))

    def test_cli_convert_and_inspect(self):
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 8,
                    "bottleneck": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8],
                    "activation": "GELU",
                    "gated": False,
                    "head_bias": True,
                }
            ],
            seed=404,
        )
        nam_path = Path(self.tmpdir.name) / "cli_test.nam"
        out_path = Path(self.tmpdir.name) / "cli_test.nama2"
        nam_path.write_text(json.dumps(doc), encoding="utf-8")

        res = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "nam_tool.py"), "convert", str(nam_path), "-o", str(out_path), "--name", "CLI Amp"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(res.returncode, 0, res.stderr)
        self.assertTrue(out_path.exists())

        res2 = subprocess.run(
            [sys.executable, str(TOOLS_DIR / "nam_tool.py"), "inspect", str(out_path)],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(res2.returncode, 0, res2.stderr)
        self.assertIn("CLI Amp", res2.stdout)
        self.assertIn("CRC-32", res2.stdout)

    def test_large_dilation_ring_wraparound_1024_samples(self):
        if self.exe is None:
            self.skipTest("No host C compiler available")
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 4,
                    "bottleneck": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2, 4, 8, 16, 32, 64, 128, 256],
                    "activation": "Tanh",
                    "gated": False,
                    "head_bias": True,
                }
            ],
            seed=505,
        )
        hdr, weights = nam_tool.parse_nam_json(doc)
        blob = nam_tool.pack_nama2(hdr, weights, fp16=False)
        hdr_u, weights_u = nam_tool.unpack_nama2(blob)

        # 1024 samples = 16 blocks of 64 -> wraps every layer's ring buffer multiple times
        samples = [
            0.3 * math.sin(2.0 * math.pi * 196.0 * n / 44100.0)
            + 0.2 * math.cos(2.0 * math.pi * 587.0 * n / 44100.0)
            for n in range(1024)
        ]
        ref_out = nam_tool.render_nama2(hdr_u, weights_u, samples)

        model_path = Path(self.tmpdir.name) / "wrap.nama2"
        in_path = Path(self.tmpdir.name) / "wrap_in.f32"
        out_path = Path(self.tmpdir.name) / "wrap_out.f32"
        model_path.write_bytes(blob)
        in_path.write_bytes(struct.pack(f"<{len(samples)}f", *samples))

        res = subprocess.run(
            [str(self.exe), str(model_path), str(in_path), str(out_path), "0"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(res.returncode, 0, res.stderr)
        c_out = list(struct.unpack(f"<{len(samples)}f", out_path.read_bytes()))
        esr = _compute_esr(ref_out, c_out)
        self.assertLess(esr, 1e-5, f"Ring wraparound ESR {esr:.3e} >= 1e-5")

    def test_48khz_cubic_resampler_phase_continuity(self):
        if self.exe is None:
            self.skipTest("No host C compiler available")
        # Construct an exact unity-gain 48 kHz identity WaveNet:
        # rechannel=[1], conv=[0,0,1], b_conv=[0], mixin=[0], layer1x1=[0]+[0], head_rechannel=[1]
        doc = {
            "version": "0.5.4",
            "architecture": "WaveNet",
            "sample_rate": 48000,
            "metadata": {"name": "48k Identity"},
            "config": {
                "layers": [
                    {
                        "input_size": 1,
                        "condition_size": 1,
                        "head_size": 1,
                        "channels": 1,
                        "kernel_size": 3,
                        "dilations": [1],
                        "activation": "Identity",
                        "gated": False,
                        "head_bias": False,
                        "layer1x1": {"active": True},
                    }
                ],
                "head_scale": 1.0,
            },
            # rechannel(1) + conv(3) + bias(1) + mixin(1) + l1x1_w(1) + l1x1_b(1) + head_rechannel(1)
            "weights": [1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0],
        }
        hdr, weights = nam_tool.parse_nam_json(doc)
        self.assertTrue(bool(hdr["flags"] & nam_tool.NAM_A2_FLAG_RESAMPLE_48K))
        blob = nam_tool.pack_nama2(hdr, weights, fp16=False)

        # Pure 440 Hz sine @ 44.1 kHz across 1024 samples (16 consecutive blocks)
        freq = 440.0
        sr = 44100.0
        samples = [0.5 * math.sin(2.0 * math.pi * freq * n / sr) for n in range(1024)]

        model_path = Path(self.tmpdir.name) / "src48.nama2"
        in_path = Path(self.tmpdir.name) / "src48_in.f32"
        out_path = Path(self.tmpdir.name) / "src48_out.f32"
        model_path.write_bytes(blob)
        in_path.write_bytes(struct.pack(f"<{len(samples)}f", *samples))

        res = subprocess.run(
            [str(self.exe), str(model_path), str(in_path), str(out_path), "0"],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(res.returncode, 0, res.stderr)
        c_out = list(struct.unpack(f"<{len(samples)}f", out_path.read_bytes()))

        # Fit A*sin(w*n) + B*cos(w*n) on steady-state tail [64..1024] to verify pure frequency preservation
        tail = c_out[64:]
        s_vec = [math.sin(2.0 * math.pi * freq * n / sr) for n in range(64, 1024)]
        c_vec = [math.cos(2.0 * math.pi * freq * n / sr) for n in range(64, 1024)]
        a_coef = 2.0 * sum(y * s for y, s in zip(tail, s_vec)) / len(tail)
        b_coef = 2.0 * sum(y * c for y, c in zip(tail, c_vec)) / len(tail)
        amp = math.hypot(a_coef, b_coef)
        fitted = [a_coef * s + b_coef * c for s, c in zip(s_vec, c_vec)]
        thd_esr = _compute_esr(fitted, tail)

        self.assertAlmostEqual(amp, 0.5, delta=0.01, msg=f"48k SRC amplitude drift: {amp}")
        self.assertLess(thd_esr, 5e-4, f"48k SRC distortion/click ESR too high: {thd_esr:.3e}")

    @staticmethod
    def _array_count_dict(layer_configs):
        arrays = []
        for idx, lc in enumerate(layer_configs):
            n = len(lc["dilations"])
            hcfg = lc.get("head") if isinstance(lc.get("head"), dict) else None
            H = int(hcfg.get("out_channels", lc.get("head_size", 1 if idx == len(layer_configs) - 1 else lc["channels"]))) if hcfg else lc.get("head_size", 1 if idx == len(layer_configs) - 1 else lc["channels"])
            HK = int(hcfg.get("kernel_size", 1)) if hcfg else 1
            h1 = lc.get("head1x1", {"active": False})
            h1a = bool(h1.get("active", False)) if isinstance(h1, dict) else bool(h1)
            h1out = int(h1.get("out_channels", H)) if (isinstance(h1, dict) and h1a) else 0
            ks = lc.get("kernel_sizes") or [int(lc.get("kernel_size", 3))] * n
            gms = lc.get("gating_mode", ["none"] * n)
            if isinstance(gms, str):
                gms = [gms] * n
            gates = [{"none": 0, "gated": 1, "blended": 2}.get(str(g).lower(), 0) for g in gms]
            acts = lc.get("activation", "Tanh")
            if isinstance(acts, list):
                ids = []
                slopes = []
                for a in acts:
                    if isinstance(a, dict):
                        t = str(a.get("type", "Tanh")).lower()
                        sl = float(a.get("negative_slope", 0.01))
                    else:
                        t, sl = str(a).lower(), 0.01
                    ids.append({"tanh": 0, "leakyrelu": 4, "silu": 5, "gelu": 8, "identity": 9}[t])
                    slopes.append(sl)
            else:
                ids = [0] * n
                slopes = [0.01] * n
            l1 = lc.get("layer1x1", {"active": True})
            l1a = bool(l1.get("active", True)) if isinstance(l1, dict) else bool(l1)
            arrays.append({
                "input_size": lc.get("input_size", 1 if idx == 0 else layer_configs[idx - 1]["channels"]),
                "condition_size": lc.get("condition_size", 1),
                "channels": lc["channels"],
                "bottleneck": lc.get("bottleneck", lc["channels"]),
                "head_size": H,
                "head_kernel_size": HK,
                "num_layers": n,
                "activation": ids[0],
                "gated": 1 if any(gates) else 0,
                "head_bias": 1 if (bool(hcfg.get("bias", False)) if hcfg else bool(lc.get("head_bias", False))) else 0,
                "layer1x1_active": 1 if l1a else 0,
                "head1x1_active": 1 if h1a else 0,
                "groups_input": lc.get("groups_input", 1),
                "groups_input_mixin": 1,
                "head1x1_out_channels": h1out,
                "leaky_slope": slopes[0],
                "dilations": lc["dilations"],
                "kernel_sizes": ks,
                "activations": ids,
                "gating_modes": gates,
                "leaky_slopes": slopes,
            })
        return arrays

    def _make_slimmable_container(self, channels=3, max_value=0.5, seed=707):
        rng = random.Random(seed)
        dils = [1, 3, 7, 17, 41, 101, 239, 1, 3, 7, 17, 41, 101, 239, 1, 13, 1, 3, 7, 17, 41, 101, 239]
        ks = [6] * 23
        ks[15] = 15
        ks[16] = 15
        lc = {
            "input_size": 1,
            "condition_size": 1,
            "head": {"out_channels": 1, "kernel_size": 16, "bias": True},
            "channels": channels,
            "bottleneck": channels,
            "kernel_sizes": ks,
            "dilations": dils,
            "activation": [{"type": "LeakyReLU", "negative_slope": 0.01}] * 23,
            "layer1x1": {"active": True, "groups": 1},
            "head1x1": {"active": False, "groups": 1},
            "groups_input": 1,
            "groups_input_mixin": 1,
            "gating_mode": ["none"] * 23,
            "secondary_activation": [None] * 23,
        }
        nw = nam_tool.expected_weights(self._array_count_dict([lc]))
        inner = {
            "version": "0.7.0",
            "architecture": "WaveNet",
            "sample_rate": 48000,
            "metadata": {},
            "config": {"layers": [lc], "head": None, "head_scale": 0.006311},
            "weights": [rng.uniform(-0.2, 0.2) for _ in range(nw)] + [0.006311],
        }
        return inner, max_value

    def test_slimmable_container_selects_fitting_submodel_and_parity(self):
        small, mv_small = self._make_slimmable_container(channels=3, max_value=0.5, seed=701)
        big, mv_big = self._make_slimmable_container(channels=8, max_value=1.0, seed=702)
        outer = {
            "version": "0.7.0",
            "architecture": "SlimmableContainer",
            "sample_rate": 48000,
            "metadata": {"name": "Slim Test", "loudness": -20.0},
            "config": {"submodels": [
                {"max_value": mv_small, "model": small},
                {"max_value": mv_big, "model": big},
            ]},
            "weights": [],
        }
        hdr, weights = nam_tool.parse_nam_json(outer)
        self.assertEqual(hdr["slimmable_max_value"], 0.5)
        self.assertEqual(len(weights), len(small["weights"]) - 1)
        self.assertTrue(hdr["flags"] & nam_tool.NAM_A2_FLAG_RESAMPLE_48K)
        self.assertEqual(hdr["name"], "Slim Test")
        self.assertEqual(hdr["arrays"][0]["head_kernel_size"], 16)
        self.assertEqual(max(hdr["arrays"][0]["kernel_sizes"]), 15)
        blob = nam_tool.pack_nama2(hdr, weights, fp16=True)
        self.assertLessEqual(len(blob), nam_tool.NAM_A2_SLOT_BYTES)
        hdr_u, w_u = nam_tool.unpack_nama2(blob)
        self.assertEqual(hdr_u["arrays"][0]["head_kernel_size"], 16)
        self.assertEqual(hdr_u["arrays"][0]["kernel_sizes"][15], 15)
        self.assertEqual(hdr_u["arrays"][0]["activations"][0], 4)
        with self.assertRaises(ValueError):
            nam_tool.parse_nam_json(outer, slimmable_choice=1.0)
        hdr05, w05 = nam_tool.parse_nam_json(outer, slimmable_choice=0.5)
        self.assertEqual(hdr05["slimmable_max_value"], 0.5)
        self.assertEqual(len(w05), len(weights))
        # C vs pure-Python parity for the 23-layer Slimmable submodel (native 44.1 kHz math;
        # 48 kHz SRC parity is covered by test_48khz_cubic_resampler_phase_continuity).
        outer_441 = json.loads(json.dumps(outer))
        outer_441["sample_rate"] = 44100
        outer_441["config"]["submodels"][0]["model"]["sample_rate"] = 44100
        self._run_c_vs_python(outer_441, fp16=True, max_esr=1e-5, use_knobs=False)

    def test_wavenet_v07_per_layer_kernels_gating_blended_and_head_conv(self):
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head": {"out_channels": 4, "kernel_size": 5, "bias": True},
                    "channels": 4,
                    "bottleneck": 4,
                    "kernel_sizes": [2, 3, 5, 1],
                    "dilations": [1, 2, 8, 32],
                    "activation": [
                        {"type": "LeakyReLU", "negative_slope": 0.05},
                        {"type": "SiLU"},
                        {"type": "GELU"},
                        {"type": "Tanh"},
                    ],
                    "gating_mode": ["none", "gated", "blended", "none"],
                    "secondary_activation": [None, "Sigmoid", "Sigmoid", None],
                    "head1x1": {"active": True, "out_channels": 3, "groups": 1},
                    "layer1x1": {"active": True, "groups": 1},
                    "head_bias": False,
                },
                {
                    "input_size": 4,
                    "condition_size": 1,
                    "head": {"out_channels": 1, "kernel_size": 3, "bias": True},
                    "channels": 4,
                    "bottleneck": 4,
                    "kernel_sizes": [3, 3, 3],
                    "dilations": [1, 4, 16],
                    "activation": "HardTanh",
                    "gating_mode": "none",
                    "layer1x1": {"active": False},
                },
            ],
            seed=909,
        )
        self._run_c_vs_python(doc, fp16=False, max_esr=1e-5)
        self._run_c_vs_python(doc, fp16=True, max_esr=1e-5)

    def test_max_kernel_and_dilation_ring_is_8192_and_parity(self):
        # Regression: K=16, dilation=512 needs ring 8192 floats. A 4096 cap silently
        # aliased history; with 9000 samples the ring wraps and C-vs-Python diverges.
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 1,
                    "bottleneck": 1,
                    "kernel_size": 16,
                    "dilations": [512],
                    "activation": "Tanh",
                    "gated": False,
                    "head_bias": True,
                }
            ],
            seed=808,
        )
        hdr, _w = nam_tool.parse_nam_json(doc)
        stats = nam_tool.estimate_dsp_load(hdr)
        self.assertEqual(stats["ring_floats"], 8192)
        self.assertTrue(stats["fits_dsp"])
        self._run_c_vs_python(doc, fp16=False, max_esr=1e-5, n_samples=9000)

    def test_mismatched_multi_array_dimensions_rejected(self):
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 4,
                    "channels": 8,
                    "kernel_size": 3,
                    "dilations": [1, 2],
                    "activation": "Tanh",
                    "gated": False,
                    "head_bias": False,
                },
                {
                    "input_size": 8,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 3,
                    "kernel_size": 3,
                    "dilations": [1, 2],
                    "activation": "Tanh",
                    "gated": False,
                    "head_bias": True,
                },
            ],
            seed=811,
        )
        with self.assertRaises(ValueError):
            nam_tool.parse_nam_json(doc)

    def test_unsupported_features_and_calibration_options(self):
        # 1. LSTM architecture rejected clearly
        with self.assertRaisesRegex(ValueError, "WaveNet"):
            nam_tool.parse_nam_json({"architecture": "LSTM", "config": {}, "weights": []})

        # 2. FiLM conditioning rejected clearly
        with self.assertRaisesRegex(ValueError, "FiLM"):
            nam_tool.parse_nam_json({
                "architecture": "WaveNet",
                "config": {
                    "layers": [
                        {
                            "channels": 4,
                            "dilations": [1],
                            "conv_pre_film": {"active": True},
                        }
                    ]
                },
                "weights": [],
            })

        # 3. Calibration flags & --no-resample work cleanly
        doc = _make_synthetic_nam(
            [
                {
                    "input_size": 1,
                    "condition_size": 1,
                    "head_size": 1,
                    "channels": 4,
                    "kernel_size": 3,
                    "dilations": [1, 2],
                    "activation": "Tanh",
                }
            ],
            seed=606,
        )
        doc["sample_rate"] = 48000
        doc["metadata"]["loudness"] = -12.0  # 6 dB louder than -18 LUFS -> -6 dB trim
        hdr, _w = nam_tool.parse_nam_json(
            doc,
            input_gain_db=6.0,
            output_gain_db=0.0,
            normalize_loudness=True,
            resample_48k=False,
        )
        self.assertFalse(bool(hdr["flags"] & nam_tool.NAM_A2_FLAG_RESAMPLE_48K))
        self.assertAlmostEqual(hdr["input_gain"], 10.0 ** (6.0 / 20.0), places=4)
        self.assertAlmostEqual(hdr["output_gain"], 10.0 ** (-6.0 / 20.0), places=4)


if __name__ == "__main__":
    unittest.main()
