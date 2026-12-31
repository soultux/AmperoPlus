# GitHub fork & manufacturer sync

This repository lives as a **fork** of the manufacturer firmware:

| Remote | URL | Purpose |
|---|---|---|
| `origin` | `https://github.com/soultux/AmperoPlus.git` | Champs Lab / Ampero+ fork (push here; renamed from `AmperoMini`, GitHub keeps redirects) |
| `upstream` | `https://github.com/hotonelabs/AmperoMini.git` | Hotone official firmware (read-only, pull updates) |

Because `origin` is a real GitHub fork of `hotonelabs/AmperoMini`, GitHub keeps the
"forked from" link and the manufacturer updates remain reachable through `upstream`.

## Branch policy

- `main` — **stable only**: builds and installs without extra testing. Only merge here after
  a build has been fully validated on the pedal.
- `champs-lab-buildNNN` — work-in-progress / release candidate for a given build
  (e.g. `champs-lab-build006`). Not merged to `main` until fully tested.

## Pulling manufacturer updates

```bash
git fetch upstream
git switch champs-lab-build006        # or the branch you are working on
git merge upstream/main               # resolve conflicts if any
```

After validating, `main` can be fast-forwarded/merged from the tested branch:

```bash
git switch main
git merge --ff-only champs-lab-build006   # if linear; otherwise regular merge
git push origin main
```
