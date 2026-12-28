// SPDX-License-Identifier: Zlib
// Copyright (C) 2005 Michael Noland (joat)
// Copyright (C) 2005 Jason Rogers (Dovoto)
// Copyright (C) 2005-2015 Dave Murphy (WinterMute)
// Copyright (C) 2023 Antonio Niño Díaz
// Modified DSi Link ARM7 core: defer physical power events to ARM9;
// retain Wi-Fi, SDMMC, input, RTC, sound and camera services during cleanup.
#include <nds.h>
#include <dswifi7.h>
#include "power_protocol.h"
static volatile bool power_pressed;
static void power_button_callback(void){power_pressed=true;}
static void vblank_handler(void){inputGetAndSend();}
int main(void){
    enableSound();
    readUserSettings();
    ledBlink(LED_ALWAYS_ON);
    touchInit();
    irqInit();
    fifoInit();
    systemCounterSetup();
    installWifiFIFO();
    installSoundFIFO();
    installSystemFIFO();
    if(isDSiMode())installCameraFIFO();
    setPowerButtonCB(power_button_callback);
    initClockIRQSystemTask();
    irqSet(IRQ_VBLANK,vblank_handler);
    irqEnable(IRQ_VBLANK);
    bool power_sent=false,exit_sent=false;
    const uint16_t mask=KEY_SELECT|KEY_START|KEY_L|KEY_R;
    for(;;){
        if(power_pressed&&!power_sent)
            power_sent=fifoSendValue32(DSILINK_POWER_CHANNEL,DSILINK_POWER_OFF);
        if(!power_pressed&&!exit_sent&&((~REG_KEYINPUT)&mask)==mask)
            exit_sent=fifoSendValue32(DSILINK_POWER_CHANNEL,DSILINK_POWER_EXIT);
        // Never exit merely because the physical power button was pressed.
        // The system FIFO handles ARM9's shutdown after file/socket cleanup.
        cothread_yield_irq(IRQ_VBLANK);
    }
}
