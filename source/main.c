#include "vault.h"
#include "ui.h"

#ifndef HOST_PREVIEW
static uint64_t clockMs(void){
    return (uint64_t)(svcGetSystemTick()*1000ULL/SYSCLOCK_ARM11);
}
static void present(Canvas *c,gfxScreen_t screen){
    u8 *fb=gfxGetFramebuffer(screen,GFX_LEFT,NULL,NULL);
    if(!fb)return;
    for(int x=0;x<c->w;x++){
        u8 *p=fb+x*240*3;
        for(int y=239;y>=0;y--){
            Color col=c->px[y*400+x];
            *p++=(u8)(col&255);
            *p++=(u8)((col>>8)&255);
            *p++=(u8)((col>>16)&255);
        }
    }
}
static void show(void){
    render();
    present(&top,GFX_TOP);
    present(&bottom,GFX_BOTTOM);
    gfxFlushBuffers();
    gfxSwapBuffers();
}
static void busyStart(void){
    aptSetHomeAllowed(false);
    aptSetSleepAllowed(false);
    Canvas *c=&bottom;
    roundrect(c,30,91,260,58,7,GOLD);
    roundrect(c,32,93,256,54,6,INK);
    center(c,F_BOLD,160,103,WHITE,"Working with your saves...");
    center(c,F_BODY,160,124,MUTED,"Please keep the SD card inserted.");
    present(&top,GFX_TOP);present(&bottom,GFX_BOTTOM);
    gfxFlushBuffers();gfxSwapBuffers();
}
static void busyEnd(void){
    aptSetHomeAllowed(true);
    aptSetSleepAllowed(true);
}
static volatile bool resumed=false;
static void onApt(APT_HookType hook,void *param){
    (void)param;
    if(hook==APTHOOK_ONRESTORE||hook==APTHOOK_ONWAKEUP)resumed=true;
}

int main(void){
    gfxInitDefault();
    gfxSet3D(false);
    aptHookCookie cookie;
    aptHook(&cookie,onApt,NULL);
    busyHook=busyStart;endHook=busyEnd;

    refresh();
    logmsg(0,"Ready. Close your game before backing up or restoring.");
    hidSetRepeatParameters(20,6);
    bool dirty=true;
    int touchStart=0,touchModal=0;
    uint64_t last=clockMs();

    while(!quit&&aptMainLoop()){
        hidScanInput();
        u32 down=hidKeysDown(),held=hidKeysHeld(),up=hidKeysUp(),rep=hidKeysDownRepeat();
        uint64_t now=clockMs(),elapsed=now-last;last=now;
        if(elapsed>100)elapsed=100;

        if(resumed){
            resumed=false;
            closeModal();touchStart=0;
            refresh();logmsg(0,"SD card rescanned after returning to the app.");
            dirty=true;
        }
        if(down&KEY_START){
            if(modal)action(B_CANCEL);
            else quit=true;
            dirty=true;
        }

        int before=modal;
        if(modal){
            if(down&KEY_B){action(B_CANCEL);dirty=true;}
            else if(modal==MODAL_RESTORE){
                bool a=(held&KEY_A)!=0,x=(held&KEY_X)!=0;
                uint64_t previous=holdMs;
                updateHold(a&&x,(held&(KEY_A|KEY_X))!=0,elapsed);
                if(previous!=holdMs||before!=modal)dirty=true;
            }
        }else{
            if(rep&KEY_UP){moveSelection(-1);dirty=true;}
            if(rep&KEY_DOWN){moveSelection(1);dirty=true;}
            if(rep&KEY_LEFT){action(B_PREV);dirty=true;}
            if(rep&KEY_RIGHT){action(B_NEXT);dirty=true;}
            if(down&(KEY_L|KEY_R)){tab=tab==TAB_LIVE?TAB_BACK:TAB_LIVE;syncScroll();dirty=true;}
            if(down&KEY_SELECT){action(B_RESCAN);dirty=true;}
            if(down&KEY_A){action(tab==TAB_LIVE?B_SELECTED:B_RESTORE);dirty=true;}
            else if(down&KEY_Y){action(B_ALL);dirty=true;}
            else if(down&KEY_X){
                if(tab==TAB_BACK)action(B_DELETE);
                dirty=true;
            }
        }
        if(before!=modal){touchStart=0;pressed=0;dirty=true;}

        touchPosition pos={0};
        if(held&KEY_TOUCH)hidTouchRead(&pos);
        if(down&KEY_TOUCH){
            touchStart=hitButton(pos.px,pos.py);
            touchModal=modal;
            pressed=touchStart;dirty=true;
        }
        if((held&KEY_TOUCH)&&touchStart){
            int p=hitButton(pos.px,pos.py)==touchStart?touchStart:0;
            if(p!=pressed){pressed=p;dirty=true;}
        }
        if(up&KEY_TOUCH){
            int act=(touchModal==modal)?pressed:0;
            touchStart=0;pressed=0;dirty=true;
            if(act)action(act);
        }
        if(dirty&&!quit){
            show();gspWaitForVBlank();dirty=false;
        }
        svcSleepThread(30LL*1000LL*1000LL);
    }
    clearPlan(&plan);
    free(live.v);free(backups.v);
    aptUnhook(&cookie);
    gfxExit();
    return 0;
}
#endif
