#pragma once

#include <stdint.h>

#include "model/flight_recorder.h"
#include "model/gesture_injector.h"

class UiNav;

namespace app {

// 串口注入状态与低侵入诊断器（UI 任务主循环消费）。
extern volatile int8_t  g_aodForceReq;
extern volatile bool    g_pendingTap;
extern volatile bool    g_pendingInteract;
extern volatile int16_t g_pendingTapX;
extern volatile int16_t g_pendingTapY;
extern volatile int8_t  g_pendingTransPage;
extern volatile int8_t  g_pendingTransDir;

extern diag::FlightRecorder<256> g_flightRec;
extern diag::GestureInjector     g_gestureInj;

void sendUsbScreenshot();
void dumpFlightTrace();
void pollSerialCommands(UiNav& nav, bool& needFull,
                        uint32_t& fpsFrames, int64_t& fpsWindowStartUs,
                        int64_t& nextFrameAt);

}  // namespace app
