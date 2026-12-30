/*
 * 配置 DSP 的定时器 2 并在中断中运行周期任务。
 * Configures DSP timer 2 and runs periodic tasks from its interrupt handler.
 */

#include "time.h"

uint32_t timeUnit = 0;

uint32_t Timer2TaskInit(uint16_t StartTime_us)
{
	qtmr_config_t qtmrConfig;
	uint32_t ipg_clock_hz=0;
	ipg_clock_hz = CLOCK_GetFreq(kCLOCK_IpgClk);

	/* Timer2 (QTMR2) clock gate is OFF in the DSP boot CCGR6; enable it before touching TMR2. */
	CLOCK_EnableClock(kCLOCK_Timer2);

	QTMR_Deinit(TMR2, kQTMR_Channel_0);

    QTMR_GetDefaultConfig(&qtmrConfig);
    qtmrConfig.primarySource = kQTMR_ClockDivide_128;
    QTMR_Init(TMR2, kQTMR_Channel_0, &qtmrConfig);

   QTMR_SetTimerPeriod(TMR2, 
					   kQTMR_Channel_0, 
	  USEC_TO_COUNT(StartTime_us, (CLOCK_GetFreq(kCLOCK_IpgClk) / 128)));

    QTMR_EnableInterrupts(TMR2, kQTMR_Channel_0, kQTMR_CompareInterruptEnable);

    QTMR_StartTimer(TMR2, kQTMR_Channel_0, kQTMR_PriSrcRiseEdge);

	timeUnit = StartTime_us;

	/* Run the Polytune/YIN background slices below the audio PendSV priority (5). */
	NVIC_SetPriority(TMR2_IRQn, 7);
    EnableIRQ(TMR2_IRQn);

	return ipg_clock_hz/128;
}

#include "app.h"
#include "tuner_engine.h"

void TMR2_IRQHandlerProcess(void)
{
	/* Low-priority background slice: audio PendSV (priority 5) can preempt this. */
	(void)TunerDspProcess();
}

void TMR2_IRQHandler(void)
{
	QTMR_ClearStatusFlags(TMR2, kQTMR_Channel_0, kQTMR_CompareFlag);
	TMR2_IRQHandlerProcess();
}
