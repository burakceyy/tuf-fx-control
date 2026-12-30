/* FX Control - ASUS TUF FX506 (FX506LH/LHB) için EC fan denetimi.
   Süreç zinciri: yönetici -> SYSTEM bekçi (--guard) -> arayüz (--ui). */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <dwmapi.h>
#include <wlanapi.h>
#include <mmdeviceapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wchar.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

#define HB_NAME L"Global\\FX506Fan_Heartbeat"

static HANDLE dev = INVALID_HANDLE_VALUE, ecMx, hb;

/* ---------- EC ---------- */
static void StartDriver(void){
    SC_HANDLE m=OpenSCManager(0,0,SC_MANAGER_CONNECT), s;
    if(!m) return;
    if((s=OpenService(m,L"AsusSAIO",SERVICE_START))){ StartService(s,0,0); CloseServiceHandle(s); }
    CloseServiceHandle(m);
}
static int Ec(BYTE op, BYTE reg, BYTE val, BYTE *out){
    for(int t=0;t<2;t++){
        if(dev==INVALID_HANDLE_VALUE){
            dev=CreateFile(L"\\\\.\\AsusSAIO",GENERIC_READ|GENERIC_WRITE,3,0,OPEN_EXISTING,0x80,0);
            if(dev==INVALID_HANDLE_VALUE){ StartDriver(); continue; }
        }
        BYTE b[16]={0}; DWORD n=0;
        b[0]=0xDD; b[1]=3; b[2]=op; b[3]=reg; b[4]=val; b[10]=(op==0x02);
        BOOL ok=DeviceIoControl(dev,0x80102070,b,16,b,16,&n,0);
        Sleep(op==0x02?5:16);
        if(ok && !*(int*)(b+12)){ if(out)*out=b[11]; return 1; }
        CloseHandle(dev); dev=INVALID_HANDLE_VALUE;
    }
    return 0;
}
#define RD(r,p) Ec(0x02,r,0,p)
#define WR(r,v) Ec(0x82,r,v,0)
static void Lock(void){ if(ecMx) WaitForSingleObject(ecMx,2500); }
static void Unlock(void){ if(ecMx) ReleaseMutex(ecMx); }
static void Release(void){ for(int f=0;f<2;f++){ WR(0x32,f); WR(0x31,0); } }
static void EcAuto(void){ Lock(); Release(); Unlock(); }
/* ---------- ayarlar ve durum ---------- */
enum { M_AUTO, M_OFF, M_CURVE, M_MANUAL, M_SMART, M_TARGET, M_MAX };
#define NP 7 /* eğri noktaları: 30..90 °C */
typedef struct { int ver, lang, mode, man[2], curve[2][NP], stop, start, cut, back, kbUse, br, fx, rgb[3], spd, ct[2][NP], ramp, safe, light, target, prof[3][2][2][NP], chg, autorun, tc[3][3], tw, th, opt[7], ns, ne, perf, gv, hold, theme, acAuto, acp, dcp, top, scr, aspm, net, clam, hib, kbAc, kbDc, pulse, kbAwake, kbSleep, kbBoot, fnBind[6], uma, fnBindEx[4], fnBindEx2[10], audioMode, scrDim, cam, camLR, camUD, camDev, micDev, spkDev, closeAct, solo, hyst, alert, trayTemp; } Cfg;
/* uygulama profili: program açıkken uygulanacak ayarlar */
typedef struct { wchar_t path[MAX_PATH]; int mode,perf,fx,kbUse,hold,target,rgb[3],man[2],curve[2][NP],ct[2][NP]; } AP;
#define NA 4
static AP ap[NA], apBase; static int apOn=-1;
#define APF(X) X(mode) X(perf) X(fx) X(kbUse) X(hold) X(target)
#define APA(X) X(rgb) X(man) X(curve) X(ct)
static void Snap(AP *a,const Cfg *c){
#define S1(f) a->f=c->f;
#define SA(f) memcpy(a->f,c->f,sizeof a->f);
    APF(S1) APA(SA)
}
static void Put(Cfg *c,const AP *a){
#define P1(f) c->f=a->f;
#define PA(f) memcpy(c->f,a->f,sizeof c->f);
    APF(P1) APA(PA)
} /* yeni alanlar sona eklenir */
static volatile int asleep, fault; static UINT tbMsg;
static Cfg cf={2,1,M_AUTO,{40,40},{{0,20,30,45,65,85,100},{0,20,30,45,65,85,100}},50,60,85,75,0,3,0,{255,122,24},1,{{30,40,50,60,70,80,90},{30,40,50,60,70,80,90}},0,1,0,70};
static int armed, peak[2]; static int zone, kbState, cpuUse, ramUse, hist[2][120]; static ULONGLONG boostEnd; static HWND ovl;
enum { O_GAME, O_NIGHT, O_POWER, O_LOG, O_OVL, O_IDLE, O_LOWBAT };
static int preset=-1, startTray, saving; static volatile LONG chgDirty; static volatile int busy, failed;
static const int PRE[4][NP]={{0,0,0,0,35,60,100},{0,0,20,30,45,70,100},{0,20,30,45,65,85,100},{30,40,55,70,85,100,100}};
static const int PT[NP]={30,40,50,60,70,80,90};
static volatile LONG kbDirty; static volatile int kbOk=1; static int page=4, extTab, umaSup=-2;
static HHOOK kbHook; static HWND mainW; static wchar_t lastKeyDbg[32];
static volatile int temp[2], rpm[2], duty[2], linkOk=1, hot, idle, dirty=1, quit;
static HANDLE wake, worker;
static int tab, drag=-1; static int mx, my;
static float sc=1;

static int Clamp(int v,int a,int b){ return v<a?a:v>b?b:v; }
static void Fix(void){
    cf.tw=Clamp(cf.tw,35,85); cf.th=Clamp(cf.th,cf.tw+1,95); cf.ns=(cf.ns+24)%24; cf.ne=(cf.ne+24)%24; cf.perf=Clamp(cf.perf,0,3); cf.gv=Clamp(cf.gv,0,8); cf.hold=!!cf.hold; cf.theme=Clamp(cf.theme,0,5); if(cf.light&&!cf.theme) cf.theme=1; cf.light=cf.theme==1; cf.acAuto=!!cf.acAuto; cf.acp=Clamp(cf.acp,0,3); cf.dcp=Clamp(cf.dcp,0,3);
    cf.br=Clamp(cf.br,0,3); cf.fx=Clamp(cf.fx,0,12); cf.spd=Clamp(cf.spd,0,2); cf.pulse=Clamp(cf.pulse,0,2); cf.audioMode=Clamp(cf.audioMode,0,5); cf.scrDim=!!cf.scrDim; cf.cam=!!cf.cam;
    cf.camLR=Clamp(cf.camLR,0,7); cf.camUD=Clamp(cf.camUD,0,7); cf.camDev=Clamp(cf.camDev,0,15); cf.micDev=Clamp(cf.micDev,0,16); cf.spkDev=Clamp(cf.spkDev,0,16); cf.closeAct=Clamp(cf.closeAct,0,2); cf.solo=!!cf.solo; cf.hyst=Clamp(cf.hyst,0,10); cf.alert=cf.alert?Clamp(cf.alert,70,95):0; cf.trayTemp=!!cf.trayTemp;
    cf.kbAwake=!!cf.kbAwake; cf.kbSleep=!!cf.kbSleep; cf.kbBoot=!!cf.kbBoot; cf.uma=Clamp(cf.uma,0,5);
    for(int i=0;i<6;i++) cf.fnBind[i]=Clamp(cf.fnBind[i],0,33);
    for(int i=0;i<4;i++) cf.fnBindEx[i]=Clamp(cf.fnBindEx[i],0,33);
    for(int i=0;i<10;i++) cf.fnBindEx2[i]=Clamp(cf.fnBindEx2[i],0,33);
    for(int i=0;i<3;i++) cf.rgb[i]=Clamp(cf.rgb[i],0,255);
    cf.lang&=1; cf.mode=Clamp(cf.mode,0,6); cf.ramp=Clamp(cf.ramp,0,2); cf.safe=!!cf.safe; cf.light=!!cf.light; cf.target=Clamp(cf.target,55,85);
    for(int f=0;f<2;f++) for(int i=0;i<NP;i++) cf.ct[f][i]=Clamp(cf.ct[f][i],30,100);
    cf.stop=Clamp(cf.stop,30,70); cf.start=Clamp(cf.start,cf.stop+3,80);
    cf.cut=Clamp(cf.cut,70,90); cf.back=Clamp(cf.back,50,cf.cut-5);
    for(int f=0;f<2;f++){ cf.man[f]=Clamp(cf.man[f],0,100);
        for(int i=0;i<NP;i++) cf.curve[f][i]=Clamp(cf.curve[f][i],0,100); }
}
static Cfg def; static wchar_t appPath[20][MAX_PATH];
static void Cfg_(int save){
    if(!save) for(int p=0;p<3;p++) for(int f=0;f<2;f++) for(int i=0;i<NP;i++){
        cf.prof[p][f][0][i]=30+10*i; cf.prof[p][f][1][i]=PRE[p==0?3:p==1?1:2][i]; }
    if(!save){ static const int D[3][3]={{0,120,255},{255,122,0},{255,0,0}}; memcpy(cf.tc,D,sizeof D); cf.tw=60; cf.th=75; cf.ns=23; cf.ne=7; }
    if(!save){ static const int EX[4]={10,8,15,16}, EX2[10]={15,11,12,18,32,22,23,7,25,19}; cf.acp=2; cf.dcp=1; cf.kbAwake=1; cf.kbSleep=1; cf.kbBoot=1; cf.scrDim=1; cf.camLR=1; cf.camUD=2; for(int i=0;i<6;i++) cf.fnBind[i]=i+1; memcpy(cf.fnBindEx,EX,sizeof EX); memcpy(cf.fnBindEx2,EX2,sizeof EX2); }
    if(!save){ cf.hyst=3; def=cf; }
    HKEY k; Cfg t=cf; DWORD n=sizeof t, an=sizeof appPath;
    if(RegCreateKeyEx(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FXControl",0,0,0,KEY_READ|KEY_WRITE,0,&k,0)) return;
    if(save){ { Cfg o=cf; if(apOn>=0) Put(&o,&apBase); RegSetValueEx(k,L"cfg",0,REG_BINARY,(BYTE*)&o,sizeof o); } RegSetValueEx(k,L"appprof",0,REG_BINARY,(BYTE*)ap,sizeof ap); RegSetValueEx(k,L"apps",0,REG_BINARY,(BYTE*)appPath,sizeof appPath); }
    else { if(!RegQueryValueEx(k,L"cfg",0,0,(BYTE*)&t,&n) && t.ver==2){ cf=t; Fix(); } RegQueryValueEx(k,L"apps",0,0,(BYTE*)appPath,&an); }
    RegCloseKey(k);
}
static void LoadAp(void){
    HKEY k; DWORD n=sizeof ap;
    if(RegOpenKeyEx(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FXControl",0,KEY_READ,&k)) return;
    RegQueryValueEx(k,L"appprof",0,0,(BYTE*)ap,&n); RegCloseKey(k);
    for(int i=0;i<NA;i++) ap[i].path[MAX_PATH-1]=0;
}
static int Interp(const int *x,const int *y,int t){
    if(t<=x[0]) return y[0];
    for(int i=1;i<NP;i++) if(t<=x[i]) return y[i-1]+(y[i]-y[i-1])*(t-x[i-1])/(x[i]>x[i-1]?x[i]-x[i-1]:1);
    return y[NP-1];
}
static int TempColor(int t){ return t<cf.tw?0:t<cf.th?1:2; }
static int Night(void){ SYSTEMTIME t; GetLocalTime(&t); return cf.ns<=cf.ne ? t.wHour>=cf.ns&&t.wHour<cf.ne : t.wHour>=cf.ns||t.wHour<cf.ne; }
static int FullScreen(void){
    HWND w=GetForegroundWindow(); wchar_t c[32]=L""; RECT r; MONITORINFO mi={sizeof mi};
    if(!w||w==GetShellWindow()) return 0;
    GetClassName(w,c,32); if(!wcscmp(c,L"WorkerW")||!wcscmp(c,L"Progman")) return 0;
    GetWindowRect(w,&r); GetMonitorInfo(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&mi);
    return r.left<=mi.rcMonitor.left&&r.top<=mi.rcMonitor.top&&r.right>=mi.rcMonitor.right&&r.bottom>=mi.rcMonitor.bottom;
}
/* ---------- klavye ışığı (ATKACPI, G-Helper ile aynı yöntem) ---------- */
static int Devs(DWORD id,const BYTE *p,int len){
    HANDLE a=CreateFile(L"\\\\.\\ATKACPI",GENERIC_READ|GENERIC_WRITE,3,0,OPEN_EXISTING,0x80,0);
    if(a==INVALID_HANDLE_VALUE) return 0;
    BYTE in[24]={'D','E','V','S'}, out[16]={0}; DWORD n=0, al=4+len;
    memcpy(in+4,&al,4); memcpy(in+8,&id,4); memcpy(in+12,p,len);
    BOOL ok=DeviceIoControl(a,0x0022240C,in,12+len,out,16,&n,0);
    CloseHandle(a); return ok && *(int*)out==1;
}
static int Hot(void){ return temp[0]>temp[1]?temp[0]:temp[1]; }
static int Dsts(DWORD id){
    HANDLE a=CreateFile(L"\\\\.\\ATKACPI",GENERIC_READ|GENERIC_WRITE,3,0,OPEN_EXISTING,0x80,0);
    if(a==INVALID_HANDLE_VALUE) return -1;
    BYTE in[16]={'D','S','T','S'}, out[16]={0}; DWORD n=0, al=8;
    memcpy(in+4,&al,4); memcpy(in+8,&id,4);
    BOOL ok=DeviceIoControl(a,0x0022240C,in,16,out,16,&n,0);
    CloseHandle(a); int v=*(int*)out; return ok&&(v&0x10000)?v&1:-1; /* -1: desteklenmiyor */
}
static volatile int eco=-1, gpuBusy; static void *nd; static int nvTried; static int (*nvOff)(void);
static volatile DWORD kbLast; /* 0: animasyon rengi yeniden yazılsın */
static void Keyboard(void){
    kbLast=0;
    static const BYTE FX[10]={0,1,2,10}, SP[]={0xE1,0xEB,0xF5};
    int level = kbState==2?0 : (kbState==3&&cf.br>1)?1 : cf.br;
    DWORD br=0x80|level;
    int ok=Devs(0x00050021,(BYTE*)&br,4);
    if(level){
        BYTE c[6]={0xB4,FX[cf.fx],cf.rgb[0],cf.rgb[1],cf.rgb[2],SP[cf.spd]};
        BYTE cmd=0xB4;
        if(cf.fx==4){ /* sıcaklık rengi: kalıcı yazma yapma */
            int k=TempColor(Hot()); for(int i=0;i<3;i++) c[2+i]=cf.tc[k][i]; c[0]=cmd=0xB3; }
        if(kbState==1){ c[0]=cmd=0xB3; c[1]=10; c[2]=255; c[3]=c[4]=0; } /* düşük pil */
        if(!Devs(0x00100056,c,6)){ /* bazı modeller ikinci kimliği kullanır */
            c[0]=0xB3; Devs(0x0010005A,c,6); c[0]=cmd; ok=Devs(0x0010005A,c,6) && ok;
        }
    }
    { BYTE st[4]={0xBD,0x01,(BYTE)((cf.kbBoot?0x02:0)|(cf.kbAwake?0x08:0)|(cf.kbSleep?0x20:0)),0};
      Devs(0x00100057,st,4); }
    kbOk=ok;
}

/* ---------- donanım iş parçacığı (arayüzü asla bekletmez) ---------- */
static DWORD WINAPI Worker(void *win){
    int cur[2]={30,30}, lastK=-1;
    timeBeginPeriod(1);
    while(!quit){
        BYTE v,hi,lo; int ok, fresh=InterlockedExchange((volatile LONG*)&dirty,0), kb=InterlockedExchange(&kbDirty,0);
        if(InterlockedExchange(&chgDirty,0)){
            if(cf.chg){ DWORD c=cf.chg; failed=!Devs(0x00120057,(BYTE*)&c,4); }
            { static const DWORD P[]={0,2,0,1}; DWORD c=P[cf.perf]; failed|=!Devs(0x00120075,(BYTE*)&c,4); }
        }
        SYSTEM_POWER_STATUS ps={0}; GetSystemPowerStatus(&ps);
        int fp=-1; /* otomasyon profili */
        if(cf.opt[O_POWER]) fp=ps.ACLineStatus==0?1:2;
        if(cf.opt[O_NIGHT] && Night()) fp=1;
        if(cf.opt[O_GAME] && FullScreen()) fp=3;
        if(cf.hold) fp=-1;
        Lock();
        ok=RD(0x00,&v); if(ok) temp[0]=v;
        if(ok && (ok=RD(0x03,&v))) temp[1]=v;
        int mx=temp[0]>temp[1]?temp[0]:temp[1];
        int cut=cf.safe?cf.cut:92, back=cf.safe?cf.back:82; /* 92 °C kesin sınır */
        if(mx>=cut) hot=1; else if(mx<=back) hot=0;
        if(mx<=cf.stop) idle=1; else if(mx>=cf.start) idle=0;
        int m=fp>=0?M_SMART:cf.mode; if(GetTickCount64()<boostEnd) m=M_MAX;
        int bios=!ok || temp[0]<10 || hot || asleep || fault || m==M_AUTO;
        int up=cf.ramp==0?8:cf.ramp==1?20:100, down=cf.ramp==0?3:cf.ramp==1?10:100;
        preset = m==M_SMART ? (fp>=0?fp:mx<60?1:mx<75?2:3) : -1;
        if(bios){ Release(); cur[0]=cur[1]=30; }
        else for(int f=0;f<2;f++){
            int t=temp[f], want;
            if(m==M_OFF || (idle && m!=M_MAX && m!=M_MANUAL)) want=0;
            else if(m==M_MAX) want=100;
            else if(m==M_MANUAL) want=cf.man[f];
            else if(m==M_TARGET) want=Clamp(cur[f]+Clamp((t-cf.target)*2,-down,up),20,100);
            else {
                static int held[2];
                if(fresh || t>held[f] || t<=held[f]-cf.hyst) held[f]=t;
                t=held[f];
                want = m==M_SMART ? Interp(PT,PRE[preset],t) : Interp(cf.ct[f],cf.curve[f],t);
                if(!fresh) want=Clamp(want,cur[f]-down,cur[f]+up);
            }
            cur[f]=want;
            if(!(WR(0x32,f) && WR(0x31,1) && WR(0x35,(want&&!rpm[f]&&want<40?40:want)*255/100))){ ok=0; Release(); break; }
        }
        for(int f=0; ok && f<2; f++){
            ok = WR(0x32,f) && RD(0x34,&hi) && RD(0x33,&lo) && RD(0x35,&v);
            if(ok){ rpm[f]=hi<<8|lo; duty[f]=(v*100+127)/255; }
        }
        static int stall[2];
        for(int f=0;f<2;f++){ stall[f]=ok&&!bios&&duty[f]>=40&&!rpm[f]?stall[f]+1:0; if(stall[f]>=8) fault=1; }
        Unlock();
        linkOk=ok;
        LASTINPUTINFO li={sizeof li}; GetLastInputInfo(&li);
        int st = cf.opt[O_LOWBAT]&&ps.ACLineStatus==0&&ps.BatteryLifePercent<=20 ? 1
               : cf.opt[O_IDLE]&&GetTickCount()-li.dwTime>60000 ? 2
               : (ps.ACLineStatus?cf.kbAc:cf.kbDc) && GetTickCount()-li.dwTime>(DWORD)(ps.ACLineStatus?cf.kbAc:cf.kbDc)*1000 ? 2 : cf.opt[O_NIGHT]&&Night() ? 3 : 0;
        if(cf.kbUse && (st!=kbState || (cf.fx==4 && TempColor(Hot())!=lastK))) kb=1;
        kbState=st;
        if(kb){ lastK=TempColor(Hot()); Keyboard(); }
        SetEvent(hb); PostMessage((HWND)win,WM_APP,0,0);
        WaitForSingleObject(wake,800);
    }
    EcAuto(); timeEndPeriod(1); return 0;
}
static void Apply(void){ InterlockedExchange((volatile LONG*)&dirty,1); SetEvent(wake); }
static void Stop(void){ quit=1; SetEvent(wake); WaitForSingleObject(worker,5000); }

/* ---------- arayüz (mantıksal 760x640, 2x çizilip küçültülür) ---------- */
static const COLORREF TH[6][6]={
 {RGB(10,12,19),RGB(21,25,37),RGB(40,47,68),RGB(238,242,250),RGB(138,148,171),RGB(255,163,64)},
 {RGB(238,241,247),RGB(255,255,255),RGB(221,227,239),RGB(22,27,40),RGB(104,113,136),RGB(240,138,29)},
 {RGB(17,7,9),RGB(30,13,17),RGB(58,26,33),RGB(255,237,239),RGB(181,134,141),RGB(255,84,98)},
 {RGB(5,12,23),RGB(13,26,45),RGB(26,48,80),RGB(230,243,255),RGB(127,157,192),RGB(56,198,255)},
 {RGB(5,15,11),RGB(13,29,22),RGB(26,54,41),RGB(226,255,239),RGB(127,175,152),RGB(46,229,157)},
 {RGB(14,9,25),RGB(27,18,44),RGB(50,36,79),RGB(243,236,255),RGB(161,144,196),RGB(185,140,255)}};
#define BG (TH[cf.theme][0])
#define CARD (TH[cf.theme][1])
#define LINE (TH[cf.theme][2])
#define TXT (TH[cf.theme][3])
#define DIM (TH[cf.theme][4])
#define ACC (TH[cf.theme][5])
#define COOL RGB(64,190,255)
#define RED RGB(242,75,85)
#define L_(tr,en) (cf.lang?(en):(tr))

static const wchar_t *face=L"Segoe UI";
/* GDI+ (sistemden yüklenir): kenarları yumuşatılmış yuvarlak kutular */
static struct { int (WINAPI *Start)(ULONG_PTR*,const void*,void*), (WINAPI *From)(HDC,void**), (WINAPI *Smooth)(void*,int), (WINAPI *Offset)(void*,int),
    (WINAPI *Path)(int,void**), (WINAPI *Arc)(void*,float,float,float,float,float,float), (WINAPI *Close)(void*), (WINAPI *Brush)(DWORD,void**),
    (WINAPI *Fill)(void*,void*,void*), (WINAPI *Pen)(DWORD,float,int,void**), (WINAPI *Draw)(void*,void*,void*),
    (WINAPI *DelG)(void*), (WINAPI *DelP)(void*), (WINAPI *DelB)(void*), (WINAPI *DelPen)(void*), (WINAPI *Line)(const float*,const float*,DWORD,DWORD,int,void**); } GP;
static int GpInit(void){
    static int state; if(state) return state>0;
    state=-1;
    HMODULE m=LoadLibraryEx(L"gdiplus.dll",0,LOAD_LIBRARY_SEARCH_SYSTEM32); if(!m) return 0;
    const char *n[]={"GdiplusStartup","GdipCreateFromHDC","GdipSetSmoothingMode","GdipSetPixelOffsetMode","GdipCreatePath","GdipAddPathArc","GdipClosePathFigure",
        "GdipCreateSolidFill","GdipFillPath","GdipCreatePen1","GdipDrawPath","GdipDeleteGraphics","GdipDeletePath","GdipDeleteBrush","GdipDeletePen","GdipCreateLineBrush"};
    void **f=(void**)&GP;
    for(int i=0;i<16;i++) if(!(f[i]=(void*)GetProcAddress(m,n[i]))) return 0;
    struct { UINT32 ver; void *cb; BOOL a,b; } in={1,0,0,0}; ULONG_PTR tok;
    if(GP.Start(&tok,&in,0)) return 0;
    state=1; return 1;
}
static DWORD Argb(COLORREF c){ return 0xFF000000u|GetRValue(c)<<16|GetGValue(c)<<8|GetBValue(c); }
static COLORREF Mix(COLORREF a,COLORREF b,double t);
static void Box(HDC h,int x,int y,int w,int ht,int rad,COLORREF c){
    int accent=c==ACC, big=w>240&&ht>=60;
    int button=rad<ht&&((ht>=24&&ht<=60&&w<=420)||(ht>60&&ht<=180&&w<=240));
    if(rad>=10&&rad<ht) rad=rad*13/10;
    if(button && drag<0 && mx>=x&&mx<x+w&&my>=y&&my<y+ht) c=Mix(c,GetKeyState(VK_LBUTTON)<0?RGB(0,0,0):RGB(255,255,255),.11);
    if(rad>1 && w>0 && ht>0 && GpInit()){
        XFORM t,one={1,0,0,1,0,0}; GetWorldTransform(h,&t); SetWorldTransform(h,&one);
        float X=x*t.eM11+t.eDx, Y=y*t.eM22+t.eDy, W=w*t.eM11, H=ht*t.eM22, d=rad*t.eM11;
        if(d>W) d=W;
        if(d>H) d=H;
        void *g=0,*path=0,*br=0,*pen=0;
        if(!GP.From(h,&g)){
            GP.Smooth(g,4); GP.Offset(g,4); GP.Path(0,&path);
            GP.Arc(path,X,Y,d,d,180,90); GP.Arc(path,X+W-d,Y,d,d,270,90); GP.Arc(path,X+W-d,Y+H-d,d,d,0,90); GP.Arc(path,X,Y+H-d,d,d,90,90); GP.Close(path);
            float p0[2]={X,Y-1}, p1[2]={X,Y+H+1};
            if(big||accent) GP.Line(p0,p1,Argb(Mix(c,RGB(255,255,255),accent?.24:.045)),Argb(c),0,&br); else GP.Brush(Argb(c),&br);
            if(br) GP.Fill(g,br,path);
            if(w>240&&ht>=60&&!GP.Pen(Argb(Mix(c,ACC,.16)),1,2,&pen)){ GP.Draw(g,pen,path); GP.DelPen(pen); }
            GP.DelB(br); GP.DelP(path); GP.DelG(g);
        }
        SetWorldTransform(h,&t); return;
    }
    SelectObject(h,GetStockObject(DC_BRUSH)); SelectObject(h,GetStockObject(NULL_PEN));
    SetDCBrushColor(h,c); RoundRect(h,x,y,x+w+1,y+ht+1,rad,rad);
}
static void Text(HDC h,const wchar_t*s,int x,int y,int w,int ht,int size,int bold,COLORREF c,UINT al){
    static struct { int sz, b; const wchar_t *fc; HFONT f; } fc[64]; static int fn;
    HFONT f=0; int temp=0;
    for(int i=0;i<fn;i++) if(fc[i].sz==size&&fc[i].b==bold&&fc[i].fc==face){ f=fc[i].f; break; }
    if(!f){
        f=CreateFont(-size,0,0,0,bold?700:400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,face);
        if(fn<64){ fc[fn].sz=size; fc[fn].b=bold; fc[fn].fc=face; fc[fn].f=f; fn++; }
        else temp=1;
    }
    HGDIOBJ o=SelectObject(h,f); RECT r={x,y,x+w,y+ht};
    SetTextColor(h,c); DrawText(h,s,-1,&r,al|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(h,o); if(temp) DeleteObject(f);
}
static HGDIOBJ Pen(HDC h,int w,COLORREF c){
    LOGBRUSH b={BS_SOLID,c,0};
    return SelectObject(h,ExtCreatePen(PS_GEOMETRIC|PS_SOLID|PS_ENDCAP_ROUND|PS_JOIN_ROUND,w,&b,0,0));
}
static void Unpen(HDC h,HGDIOBJ o){ DeleteObject(SelectObject(h,o)); }
static void ArcDeg(HDC h,int cx,int cy,int r,double sweep,COLORREF c){
    double a=225*3.14159265/180, b=(225-sweep)*3.14159265/180;
    if(sweep<1) return;
    HGDIOBJ o=Pen(h,11,c);
    Arc(h,cx-r,cy-r,cx+r,cy+r,cx+(int)(r*cos(a)),cy-(int)(r*sin(a)),cx+(int)(r*cos(b)),cy-(int)(r*sin(b)));
    Unpen(h,o);
}
static void Gauge(HDC h,int f){
    wchar_t s[32]; int x=20+f*366, t=temp[f];
    COLORREF c=t>=cf.cut-5?RED:t>=cf.start?ACC:COOL;
    Box(h,x,64,354,150,20,CARD);
    Box(h,x+42,99,88,88,88,Mix(CARD,c,.13));
    SetArcDirection(h,AD_CLOCKWISE);
    ArcDeg(h,x+86,143,58,270,LINE); ArcDeg(h,x+86,143,58,270.0*Clamp(t,0,100)/100,c);
    swprintf(s,32,L"%d°",t); Text(h,s,x+36,116,100,50,38,1,TXT,DT_CENTER);
    Text(h,f?L"GPU":L"CPU",x+36,176,100,22,14,1,DIM,DT_CENTER);
    swprintf(s,32,L"%d",rpm[f]); Text(h,s,x+170,88,170,50,40,1,c,DT_LEFT);
    Text(h,L"RPM",x+172,134,80,20,13,0,DIM,DT_LEFT);
    swprintf(s,32,L"%ls %d%%",L_(L"Fan gücü",L"Fan power"),duty[f]); Text(h,s,x+172,162,170,22,15,0,TXT,DT_LEFT);
    swprintf(s,32,L"%ls %d°",L_(L"En yüksek",L"Peak"),peak[f]); Text(h,s,x+172,184,170,22,13,0,DIM,DT_LEFT);
}
static int PX(int t){ return 70+(t-30)*648/70; }
static int PY(int p){ return 466-p*125/100; }
static COLORREF Mix(COLORREF a,COLORREF b,double t);
static void Seg(HDC h,const wchar_t**n,int cnt,int sel,int y){
    Box(h,32,y-4,696,44,16,BG);
    for(int i=0;i<cnt;i++){ int x=36+i*688/cnt, w=(36+(i+1)*688/cnt)-x;
        Box(h,x+2,y,w-4,36,12,sel==i?ACC:Mix(CARD,BG,.35));
        Text(h,n[i],x+2,y,w-4,36,cnt>6?13:14,1,sel==i?RGB(13,15,21):TXT,DT_CENTER);
    }
}
static const COLORREF SW[]={RGB(255,0,0),RGB(255,122,24),RGB(255,220,0),RGB(0,255,80),RGB(0,220,255),RGB(0,60,255),RGB(170,0,255),RGB(255,255,255)};
static int *Color(void){ return cf.fx==4?cf.tc[zone]:cf.rgb; }
static volatile int camSt, camRun; static HANDLE camTh; static wchar_t camDbg[32];
static void PaintKb(HDC h){
    const wchar_t *br[]={L_(L"Kapalı",L"Off"),L_(L"Düşük",L"Low"),L_(L"Orta",L"Medium"),L_(L"Yüksek",L"High")};
    const wchar_t *fx[]={L_(L"Sabit",L"Static"),L_(L"Nefes",L"Breathing"),L_(L"Renk döngüsü",L"Color cycle"),L_(L"Yanıp sönme",L"Strobe"),L_(L"Sıcaklık",L"Temperature")};
    const wchar_t *sp[]={L_(L"Yavaş",L"Slow"),L_(L"Normal",L"Normal"),L_(L"Hızlı",L"Fast")};
    wchar_t s[16];
    Box(h,20,64,720,86,20,CARD); Text(h,L_(L"Parlaklık",L"Brightness"),36,68,280,26,14,1,DIM,DT_LEFT); Seg(h,br,4,cf.br,102);
    { const wchar_t *ps[]={L_(L"Uyanış",L"Awake"),L_(L"Uyku",L"Sleep"),L_(L"Açılış",L"Boot")}; int pv[]={cf.kbAwake,cf.kbSleep,cf.kbBoot};
      for(int i=0;i<3;i++){ int x=360+i*124; Box(h,x,69,116,26,10,pv[i]?ACC:LINE); Text(h,ps[i],x,69,116,26,12,1,pv[i]?RGB(13,15,21):DIM,DT_CENTER); } }
    Box(h,20,162,720,130,20,CARD); Text(h,L_(L"Efekt",L"Effect"),36,166,180,26,14,1,DIM,DT_LEFT); Seg(h,fx,5,cf.fx,200);
    { const wchar_t *ca[]={L_(L"Yok",L"None"),L_(L"Efekt",L"Effect"),L_(L"Parlaklık",L"Bright."),L_(L"Ses Modu",L"Audio"),L_(L"Perf.",L"Perf."),L_(L"Fan",L"Fan"),L_(L"Ses",L"Vol."),L_(L"Hz",L"Hz")};
      if(cf.cam){ wchar_t b1[32], b2[32]; swprintf(b1,32,L"◀▶ %ls",ca[cf.camLR]); swprintf(b2,32,L"▲▼ %ls",ca[cf.camUD]);
          Box(h,320,167,138,26,10,LINE); Text(h,b1,320,167,138,26,12,1,TXT,DT_CENTER);
          Box(h,464,167,138,26,10,LINE); Text(h,b2,464,167,138,26,12,1,TXT,DT_CENTER);
          Box(h,608,167,116,26,10,ACC); Text(h,L_(L"Kamera: Açık",L"Cam: On"),608,167,116,26,12,1,RGB(13,15,21),DT_CENTER); }
      else { Box(h,504,167,220,26,10,LINE); Text(h,L_(L"Kamera Hareketi: Kapalı",L"Camera Gesture: Off"),504,167,220,26,12,1,DIM,DT_CENTER); } }
    const wchar_t *sx[]={L_(L"Gökkuşağı",L"Rainbow"),L_(L"Alev",L"Fire"),L_(L"Polis",L"Police"),L_(L"CPU yükü",L"CPU load"),L_(L"Pil",L"Battery"),L_(L"Ses",L"Audio"),L_(L"Ekran",L"Screen"),L_(L"İmleç",L"Cursor")};
    Seg(h,sx,8,cf.fx-5,246);
    XFORM down={1,0,0,1,0,44}; ModifyWorldTransform(h,&down,MWT_LEFTMULTIPLY);
    Box(h,20,260,720,240,20,CARD); int *cc=Color();
    if(cf.fx==4){
        const wchar_t *zn[]={L_(L"Serin",L"Cool"),L_(L"Ilık",L"Warm"),L_(L"Sıcak",L"Hot")}; wchar_t z[32];
        for(int i=0;i<3;i++){ Box(h,36+i*232,265,224,28,10,zone==i?LINE:BG);
            swprintf(z,32,L"● %ls %ls%d°",zn[i],i?L"≥":L"<",i==2?cf.th:cf.tw);
            Text(h,z,36+i*232,265,224,28,14,1,RGB(cf.tc[i][0],cf.tc[i][1],cf.tc[i][2]),DT_CENTER); }
    } else Text(h,L_(L"Renk",L"Color"),36,266,300,26,14,1,DIM,DT_LEFT);
    for(int i=0;i<8;i++) Box(h,36+i*66,298,48,48,16,SW[i]);
    Box(h,580,298,144,48,16,RGB(cc[0],cc[1],cc[2]));
    for(int i=0;i<3;i++){
        int y=380+i*42, v=cc[i]; COLORREF c=i==0?RED:i==1?RGB(60,210,110):COOL;
        Text(h,i==0?L"R":i==1?L"G":L"B",44,y-14,40,28,15,1,c,DT_LEFT);
        Box(h,100,y-4,540,8,8,LINE); Box(h,100,y-4,v*540/255,8,8,c); Box(h,89+v*540/255,y-11,22,22,22,TXT);
        swprintf(s,16,L"%d",v); Text(h,s,655,y-14,70,28,16,1,TXT,DT_RIGHT);
    }
    Box(h,20,512,720,86,20,CARD);
    if(cf.fx==4) Text(h,L_(L"Sıcaklık eşikleri",L"Temperature thresholds"),36,518,300,26,14,1,DIM,DT_LEFT);
    if(cf.fx==4) for(int i=0;i<2;i++){ int x=36+i*352; wchar_t z[48];
        swprintf(z,48,L"%ls: %d °C",i?L_(L"Sıcak eşiği",L"Hot from"):L_(L"Ilık eşiği",L"Warm from"),i?cf.th:cf.tw);
        Box(h,x,548,40,40,12,LINE); Text(h,L"−",x,548,40,40,22,1,TXT,DT_CENTER);
        Text(h,z,x+40,548,256,40,16,1,TXT,DT_CENTER);
        Box(h,x+296,548,40,40,12,LINE); Text(h,L"+",x+296,548,40,40,22,1,TXT,DT_CENTER); }
    else if(cf.fx==11){
        Text(h,L_(L"Ekran Modu",L"Screen Mode"),36,518,240,26,14,1,DIM,DT_LEFT);
        { int on=cf.scrDim;
          Box(h,464,518,260,26,10,on?ACC:LINE);
          Text(h,on?L_(L"Baskınlığa göre parlaklık: Açık",L"Dominance brightness: On"):L_(L"Baskınlığa göre parlaklık: Kapalı",L"Dominance brightness: Off"),464,518,260,26,12,1,on?RGB(13,15,21):TXT,DT_CENTER); }
        Seg(h,sp,3,cf.spd,550);
    }
    else if(cf.fx==10||cf.pulse){
        const wchar_t *am[]={L_(L"Seçili Renk",L"Selected"),L_(L"Gökkuşağı",L"Rainbow"),L_(L"Seviye",L"VU Meter"),L_(L"Buz & Ateş",L"Ice & Fire"),L_(L"Parti",L"Party"),L_(L"Çakar",L"Strobe")};
        Text(h,L_(L"Sese Duyarlı Mod",L"Audio Reactive Mode"),36,518,300,26,14,1,DIM,DT_LEFT);
        { const wchar_t *s1=L_(L"Hoparlör",L"Speaker"), *s2=L_(L"Mikrofon",L"Microphone");
          int m1=cf.pulse!=2;
          Box(h,484,517,116,26,10,m1?ACC:LINE); Text(h,s1,484,517,116,26,12,1,m1?RGB(13,15,21):DIM,DT_CENTER);
          Box(h,608,517,116,26,10,!m1?ACC:LINE); Text(h,s2,608,517,116,26,12,1,!m1?RGB(13,15,21):DIM,DT_CENTER); }
        Seg(h,am,6,cf.audioMode,550);
    }
    else { Text(h,L_(L"Efekt hızı",L"Effect speed"),36,518,300,26,14,1,DIM,DT_LEFT); Seg(h,sp,3,cf.spd,550); }
    if(!kbOk) Text(h,L_(L"Klavye ışığı ayarlanamadı",L"Could not set the keyboard light"),20,610,720,24,13,0,ACC,DT_CENTER);
    else if(cf.cam){
        const wchar_t *ca[]={L_(L"Yok",L"None"),L_(L"Efekt",L"Effect"),L_(L"Parlaklık",L"Brightness"),L_(L"Ses Modu",L"Audio Mode"),L_(L"Perf. Modu",L"Perf. Mode"),L_(L"Fan Modu",L"Fan Mode"),L_(L"Ses",L"Volume"),L_(L"Yenileme Hızı",L"Refresh Hz")};
        wchar_t cm[128];
        if(camSt<0) swprintf(cm,128,L"%ls",L_(L"Kamera bulunamadı veya başka bir uygulama kullanıyor.",L"Camera not found or in use by another app."));
        else if(camSt==0) swprintf(cm,128,L"%ls",L_(L"Kamera başlatılıyor...",L"Starting camera..."));
        else swprintf(cm,128,L_(L"Kamera hazır • Sağa/Sola: %ls • Yukarı/Aşağı: %ls%ls",L"Camera ready • Left/Right: %ls • Up/Down: %ls%ls"),ca[cf.camLR],ca[cf.camUD],camDbg);
        Text(h,cm,20,610,720,24,13,0,camSt<0?RED:ACC,DT_CENTER);
    }
    else {
        const wchar_t *desc[]={
            L_(L"Klavye seçili renkte sabit yanar.",L"Keyboard stays lit in the selected color."),
            L_(L"Seçili renkte yumuşak nefes alma efekti.",L"Smooth breathing effect in the selected color."),
            L_(L"Tüm renkler arasında sürekli geçiş yapar.",L"Continuously cycles through all colors."),
            L_(L"Seçili renkte yanıp söner.",L"Strobes in the selected color."),
            L_(L"Bölge seçip rengini belirleyin. Işık, CPU sıcaklığına göre renk değiştirir.",L"Color follows CPU temperature; pick a zone to edit its color."),
            L_(L"Gökkuşağı renkleri akıcı biçimde döner.",L"Smoothly flows through rainbow colors."),
            L_(L"Sıcak alev tonlarında dinamik titreşim.",L"Dynamic flicker in warm flame tones."),
            L_(L"Kırmızı ve mavi çakar efekti.",L"Red and blue strobe effect."),
            L_(L"İşlemci kullanımına göre yeşilden kırmızıya döner.",L"Shifts from green to red based on CPU load."),
            L_(L"Pil yüzdesine göre yeşilden kırmızıya döner.",L"Shifts from green to red based on battery level."),
            L_(L"Hoparlör veya mikrofon sesine göre tepki verir; alttan mod seçin.",L"Reacts to speaker or microphone audio; pick a mode below."),
            cf.scrDim?L_(L"Ekrandaki baskın renge ve parlaklık yoğunluğuna otomatik uyum sağlar.",L"Matches the dominant screen color and scales brightness with dominance.")
                     :L_(L"Ekrandaki baskın renge tam parlaklıkta uyum sağlar.",L"Matches the dominant screen color at full brightness."),
            L_(L"Fare imlecinin altındaki rengi canlı olarak klavyeye yansıtır.",L"Mirrors the live color under your mouse cursor onto the keyboard.")
        };
        Text(h,desc[Clamp(cf.fx,0,12)],20,610,720,24,13,0,DIM,DT_CENTER);
    }
}
/* açılışta başlatma: güvenlik için exe Program Files'a kopyalanır */
static DWORD WINAPI Autorun(void *p){
    int on=(int)(INT_PTR)p, ok=1;
    wchar_t exe[MAX_PATH], dir[MAX_PATH], dst[MAX_PATH], sys[MAX_PATH], ps[MAX_PATH+64], cmd[1600];
    ExpandEnvironmentStrings(L"%ProgramW6432%\\FXControl",dir,MAX_PATH);
    swprintf(dst,MAX_PATH,L"%ls\\FXControl.exe",dir);
    GetModuleFileName(0,exe,MAX_PATH); GetSystemDirectory(sys,MAX_PATH);
    swprintf(ps,MAX_PATH+64,L"%ls\\WindowsPowerShell\\v1.0\\powershell.exe",sys);
    if(on){
        CreateDirectory(dir,0);
        if(_wcsicmp(exe,dst)) ok=CopyFile(exe,dst,FALSE);
        swprintf(cmd,1600,L"powershell -NoProfile -Command \"try{$u=(Get-CimInstance Win32_ComputerSystem).UserName;"
          L"Register-ScheduledTask -TaskName FXControl -Force -ErrorAction Stop "
          L"-Action (New-ScheduledTaskAction -Execute '%ls' -Argument '--tray') "
          L"-Trigger (New-ScheduledTaskTrigger -AtLogOn -User $u) "
          L"-Principal (New-ScheduledTaskPrincipal -UserId $u -LogonType Interactive -RunLevel Highest) "
          L"-Settings (New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit 0)}catch{exit 1}\"",dst);
    } else wcscpy(cmd,L"powershell -NoProfile -Command \"try{Unregister-ScheduledTask -TaskName FXControl -Confirm:$false -ErrorAction Stop}catch{exit 1}\"");
    STARTUPINFO si={sizeof si}; PROCESS_INFORMATION pi; DWORD code=1;
    if(ok && CreateProcess(ps,cmd,0,0,FALSE,CREATE_NO_WINDOW,0,0,&si,&pi)){
        WaitForSingleObject(pi.hProcess,30000); GetExitCodeProcess(pi.hProcess,&code);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }
    if(!code){ cf.autorun=on; Cfg_(1); }
    failed=code!=0; busy=0; return 0;
}
static int mx=-999, my=-999, tick, closeSel, closeChk; static HWND closeWin; static double ang[2];
static void CamToggle(HWND w,int on);
static float MicPeak(int on);
static volatile int spkReset;
static int ListCamDevs(wchar_t out[][64],int maxN){
    static const GUID gSrcType={0xc60ac5fe,0x252a,0x478f,{0xa0,0xef,0xbc,0x8f,0xa5,0xf7,0xca,0xd3}},
        gVidCap={0x8ac3587a,0x4ae7,0x42d8,{0x99,0xe0,0x0a,0x60,0x13,0xee,0xf9,0x0f}},
        gName={0x60d0e559,0x52f8,0x4fa2,{0xbb,0xce,0xac,0xdb,0x34,0xa8,0xec,0x01}};
    HMODULE mPlat=LoadLibrary(L"mfplat.dll"), mMf=LoadLibrary(L"mf.dll");
    HRESULT (WINAPI *mfStart)(ULONG,DWORD)=mPlat?(void*)GetProcAddress(mPlat,"MFStartup"):0;
    HRESULT (WINAPI *mfStop)(void)=mPlat?(void*)GetProcAddress(mPlat,"MFShutdown"):0;
    HRESULT (WINAPI *mfAttr)(IMFAttributes**,UINT32)=mPlat?(void*)GetProcAddress(mPlat,"MFCreateAttributes"):0;
    HRESULT (WINAPI *mfEnum)(IMFAttributes*,IMFActivate***,UINT32*)=mMf?(void*)GetProcAddress(mMf,"MFEnumDeviceSources"):0;
    if(!mfStart||!mfStop||!mfAttr||!mfEnum) return 0;
    CoInitialize(0);
    if(FAILED(mfStart(MF_VERSION,1))) return 0;
    IMFAttributes *ea=0; IMFActivate **devs=0; UINT32 n=0; int cnt=0;
    if(SUCCEEDED(mfAttr(&ea,1))&&SUCCEEDED(ea->lpVtbl->SetGUID(ea,&gSrcType,&gVidCap))&&SUCCEEDED(mfEnum(ea,&devs,&n))){
        for(UINT32 i=0;i<n&&cnt<maxN;i++){
            UINT32 len=0;
            if(FAILED(devs[i]->lpVtbl->GetString(devs[i],&gName,out[cnt],64,&len))||!out[cnt][0])
                swprintf(out[cnt],64,L"%ls %u",L_(L"Kamera",L"Camera"),i+1);
            cnt++;
        }
    }
    if(devs){ for(UINT32 i=0;i<n;i++) devs[i]->lpVtbl->Release(devs[i]); CoTaskMemFree(devs); }
    if(ea) ea->lpVtbl->Release(ea);
    mfStop();
    return cnt;
}
static int ListSpkDevs(wchar_t out[][64],int maxN){
    static const GUID CL={0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}},
        IE={0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}};
    static const PROPERTYKEY PKEY_NAME={{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};
    CoInitialize(0); IMMDeviceEnumerator *en=0; IMMDeviceCollection *col=0; int cnt=0;
    if(!CoCreateInstance(&CL,0,CLSCTX_ALL,&IE,(void**)&en)){
        if(!en->lpVtbl->EnumAudioEndpoints(en,eRender,DEVICE_STATE_ACTIVE,&col)){
            UINT n=0; col->lpVtbl->GetCount(col,&n);
            for(UINT i=0;i<n&&cnt<maxN;i++){
                IMMDevice *d=0; IPropertyStore *ps=0;
                if(!col->lpVtbl->Item(col,i,&d)){
                    if(!d->lpVtbl->OpenPropertyStore(d,STGM_READ,&ps)){
                        PROPVARIANT pv; PropVariantInit(&pv);
                        if(!ps->lpVtbl->GetValue(ps,&PKEY_NAME,&pv)&&pv.vt==VT_LPWSTR&&pv.pwszVal) wcsncpy(out[cnt],pv.pwszVal,63);
                        else swprintf(out[cnt],64,L"%ls %u",L_(L"Hoparlör",L"Speaker"),i+1);
                        out[cnt][63]=0; PropVariantClear(&pv); ps->lpVtbl->Release(ps);
                    }
                    d->lpVtbl->Release(d); cnt++;
                }
            }
            col->lpVtbl->Release(col);
        }
        en->lpVtbl->Release(en);
    }
    return cnt;
}
static wchar_t devNm[3][64]; static int devInit;
static void RefreshDevNames(void){
    devInit=1;
    wchar_t c[8][64]={0}; int nc=ListCamDevs(c,8);
    if(nc>0) wcscpy(devNm[0],c[Clamp(cf.camDev,0,nc-1)]); else wcscpy(devNm[0],L_(L"Bulunamadı",L"Not found"));
    if(cf.micDev==0) wcscpy(devNm[1],L_(L"Varsayılan",L"Default"));
    else { WAVEINCAPSW wc={0}; if(!waveInGetDevCapsW(cf.micDev-1,&wc,sizeof wc)) wcsncpy(devNm[1],wc.szPname,63); else wcscpy(devNm[1],L_(L"Varsayılan",L"Default")); }
    if(cf.spkDev==0) wcscpy(devNm[2],L_(L"Varsayılan",L"Default"));
    else { wchar_t s[16][64]={0}; int ns=ListSpkDevs(s,16); if(cf.spkDev<=ns) wcscpy(devNm[2],s[cf.spkDev-1]); else wcscpy(devNm[2],L_(L"Varsayılan",L"Default")); }
}
static void PickDevMenu(HWND w,int kind){
    HMENU m=CreatePopupMenu();
    if(kind==0){
        wchar_t c[8][64]={0}; int nc=ListCamDevs(c,8);
        if(!nc) AppendMenu(m,MF_GRAYED,0,L_(L"Kamera bulunamadı",L"No camera found"));
        for(int i=0;i<nc;i++) AppendMenu(m,cf.camDev==i?MF_CHECKED:0,100+i,c[i]);
    } else if(kind==1){
        int nm=waveInGetNumDevs();
        AppendMenu(m,cf.micDev==0?MF_CHECKED:0,100,L_(L"Varsayılan",L"Default"));
        for(int i=0;i<nm&&i<16;i++){ WAVEINCAPSW wc={0}; if(!waveInGetDevCapsW(i,&wc,sizeof wc)) AppendMenu(m,cf.micDev==i+1?MF_CHECKED:0,101+i,wc.szPname); }
    } else {
        wchar_t s[16][64]={0}; int ns=ListSpkDevs(s,16);
        AppendMenu(m,cf.spkDev==0?MF_CHECKED:0,100,L_(L"Varsayılan",L"Default"));
        for(int i=0;i<ns;i++) AppendMenu(m,cf.spkDev==i+1?MF_CHECKED:0,101+i,s[i]);
    }
    POINT pt; GetCursorPos(&pt); SetForegroundWindow(w);
    int r=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,w,0);
    PostMessage(w,WM_NULL,0,0); DestroyMenu(m);
    if(r>=100){
        int v=r-100;
        if(kind==0){ cf.camDev=v; if(cf.cam){ CamToggle(w,0); CamToggle(w,1); } }
        else if(kind==1){ cf.micDev=v; MicPeak(0); }
        else { cf.spkDev=v; spkReset=1; }
        RefreshDevNames(); Cfg_(1);
    }
}
static void PaintSet(HDC h){
    if(!devInit) RefreshDevNames();
    const wchar_t *ch[]={L"%60",L"%80",L"%100"}, *lg[]={L"Türkçe",L"English"}, *th[]={L_(L"Koyu",L"Dark"),L_(L"Açık",L"Light"),L_(L"Kırmızı",L"Red"),L_(L"Okyanus",L"Ocean"),L_(L"Yeşil",L"Green"),L_(L"Mor",L"Purple")};
    if(cf.lang){ ch[0]=L"60%"; ch[1]=L"80%"; ch[2]=L"100%"; }
    Box(h,20,64,720,216,20,CARD); Text(h,L_(L"Genel",L"General"),36,72,300,26,14,1,ACC,DT_LEFT);
    Text(h,L_(L"Windows ile birlikte tepside başlat",L"Start in the tray with Windows"),36,108,500,36,15,0,TXT,DT_LEFT);
    Box(h,604,108,120,36,14,cf.autorun?ACC:LINE);
    Text(h,busy?L"…":cf.autorun?L_(L"Açık",L"On"):L_(L"Kapalı",L"Off"),604,108,120,36,14,1,cf.autorun?RGB(13,15,21):TXT,DT_CENTER);
    Text(h,L_(L"Dil",L"Language"),36,164,200,36,15,0,TXT,DT_LEFT); Text(h,L_(L"Tema",L"Theme"),36,220,200,36,15,0,TXT,DT_LEFT);
    for(int i=0;i<2;i++){
        Box(h,478+i*126,164,120,36,14,cf.lang==i?ACC:LINE); Text(h,lg[i],478+i*126,164,120,36,14,1,cf.lang==i?RGB(13,15,21):TXT,DT_CENTER);
    }
    for(int i=0;i<6;i++){ int x=154+i*96; Box(h,x,220,90,36,14,cf.theme==i?TH[i][5]:TH[i][1]); Box(h,x+8,233,10,10,10,TH[i][5]);
        Text(h,th[i],x+18,220,70,36,13,1,cf.theme==i?RGB(13,15,21):TH[i][3],DT_CENTER); }
    Box(h,20,292,720,102,20,CARD); Text(h,L_(L"Pil şarj sınırı",L"Battery charge limit"),36,300,400,26,14,1,ACC,DT_LEFT);
    Seg(h,ch,3,cf.chg==60?0:cf.chg==80?1:cf.chg==100?2:-1,342);
    Box(h,20,406,720,168,20,CARD); Text(h,L_(L"Aygıt Seçimi (Kamera / Ses)",L"Device Selection (Camera / Audio)"),36,414,400,26,14,1,ACC,DT_LEFT);
    { const wchar_t *dl[]={L_(L"Kamera",L"Camera"),L_(L"Mikrofon",L"Microphone"),L_(L"Hoparlör",L"Speaker")};
      for(int i=0;i<3;i++){ int y=446+i*40, hov=mx>=478&&mx<724&&my>=y&&my<y+32;
          Text(h,dl[i],36,y,280,32,14,0,TXT,DT_LEFT);
          Box(h,478,y,246,32,12,hov?Mix(LINE,ACC,.35):LINE); Text(h,devNm[i],486,y,230,32,13,1,TXT,DT_CENTER); } }
    Box(h,20,586,720,66,20,CARD);
    Box(h,36,600,688,38,14,armed?RED:LINE);
    Text(h,armed?L_(L"Emin misiniz? Onaylamak için tekrar tıklayın",L"Are you sure? Click again to confirm"):L_(L"Ayarları varsayılana döndür",L"Reset settings to default"),36,600,688,38,14,1,TXT,DT_CENTER);
    if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),20,658,720,24,14,0,ACC,DT_CENTER);
}
static void AppOff(void); static void ApplyAll(HWND w);
static void SetClick(HWND w,int x,int y){
    int was=armed; armed=failed=0;
    if(x>=604&&x<724&&y>=108&&y<144){ if(!busy){ busy=1; CloseHandle(CreateThread(0,0,Autorun,(void*)(INT_PTR)!cf.autorun,0,0)); } return; }
    if(x>=478&&x<724&&y>=164&&y<200) cf.lang=x>=604;
    else if(x>=154&&x<724&&y>=220&&y<256){ cf.theme=Clamp((x-154)/96,0,5); cf.light=cf.theme==1; BOOL d=!cf.light; DwmSetWindowAttribute(w,20,&d,sizeof d); }
    else if(x>=36&&x<724&&y>=342&&y<378){ static const int V[]={60,80,100}; cf.chg=V[Clamp((x-36)*3/688,0,2)]; chgDirty=1; }
    else if(x>=478&&x<724&&y>=446&&y<566){ int i=(y-446)/40, ry=(y-446)%40; if(i<3&&ry<32) PickDevMenu(w,i); return; }
    else if(x>=36&&x<724&&y>=600&&y<638){
        if(!was){ armed=1; return; }
        int ar=cf.autorun; AppOff(); cf=def; cf.autorun=ar; cf.chg=100; cf.kbUse=1;
        memset(appPath,0,sizeof appPath); memset(ap,0,sizeof ap);
        ApplyAll(w); BOOL d=1; DwmSetWindowAttribute(w,20,&d,sizeof d); RefreshDevNames();
        if(ar&&!busy){ busy=1; CloseHandle(CreateThread(0,0,Autorun,0,0,0)); }
        return;
    }
    else return;
    Cfg_(1); Apply();
}
/* tepsi simgesinde sıcaklık */
static int Hz(int set){
    DEVMODE d={0}; d.dmSize=sizeof d; EnumDisplaySettings(0,ENUM_CURRENT_SETTINGS,&d);
    if(set){ int want=d.dmDisplayFrequency>60?60:0;
        if(!want){ DEVMODE m={0}; m.dmSize=sizeof m;
            for(int i=0;EnumDisplaySettings(0,i,&m);i++) if(m.dmPelsWidth==d.dmPelsWidth&&m.dmPelsHeight==d.dmPelsHeight&&(int)m.dmDisplayFrequency>want) want=m.dmDisplayFrequency; }
        d.dmDisplayFrequency=want; d.dmFields=DM_DISPLAYFREQUENCY; ChangeDisplaySettings(&d,CDS_UPDATEREGISTRY); }
    return d.dmDisplayFrequency;
}
/* Sistem sekmesi: {öğe, x, y, genişlik} — çizim ve tıklama aynı tabloyu kullanır */
static const int IT[12][4]={{0,32,96,338},{2,32,132,338},{1,32,168,338},{7,32,204,338},{8,32,240,338},{11,32,276,338},
    {9,390,100,338},{10,390,140,338},{5,390,230,338},{6,390,270,338},{4,370,336,176},{3,552,336,176}};
static void PaintSys(HDC h){
    const wchar_t *n[]={L_(L"Oyun modu (tam ekranda Turbo)",L"Game mode (Turbo in full screen)"),L_(L"Gece modu (sessiz fan, kısık ışık)",L"Night mode (quiet fans, dim light)"),
        L_(L"Pilde Sessiz, fişte Dengeli",L"Silent on battery, Balanced on AC"),L_(L"Kayıt (CSV)",L"CSV log"),L_(L"Ekran göstergesi",L"Overlay"),
        L_(L"Boştayken söndür (1 dk)",L"Turn off when idle (1 min)"),L_(L"Pil %20 altında kırmızı uyarı",L"Red alert below 20% battery"),
        L_(L"Gece başlangıcı",L"Night starts"),L_(L"Gece bitişi",L"Night ends"),L_(L"Performans modu",L"Performance mode"),L_(L"Yenileme hızı",L"Refresh rate"),L_(L"Hızlı soğutma (3 dk)",L"Quick cooling (3 min)")};
    const wchar_t *pm[]={L"Windows",L_(L"Sessiz",L"Silent"),L_(L"Performans",L"Performance"),L"Turbo"};
    wchar_t t[96]; int b=(int)(boostEnd>GetTickCount64()?(boostEnd-GetTickCount64())/1000:0);
    Box(h,20,64,362,252,20,CARD); Text(h,L_(L"Fan otomasyonu",L"Fan automation"),32,68,300,26,14,1,ACC,DT_LEFT);
    Box(h,378,64,362,122,20,CARD); Text(h,L_(L"Ekran ve performans",L"Display and performance"),390,68,300,26,14,1,ACC,DT_LEFT);
    Box(h,378,194,362,122,20,CARD); Text(h,L_(L"Klavye ışığı",L"Keyboard light"),390,198,300,26,14,1,ACC,DT_LEFT);
    Box(h,20,328,720,344,20,CARD); Text(h,L_(L"İzleme",L"Monitoring"),32,336,200,32,14,1,ACC,DT_LEFT);
    for(int k=0;k<12;k++){
        int i=IT[k][0], x=IT[k][1], y=IT[k][2], w=IT[k][3], vw=i==3||i==4?58:96;
        int on=i<7?cf.opt[i]:i==11&&b;
        if(i<7) swprintf(t,96,L"%ls",on?L_(L"Açık",L"On"):L_(L"Kapalı",L"Off"));
        else if(i==7||i==8) swprintf(t,96,L"%02d:00",i==7?cf.ns:cf.ne);
        else if(i==9) swprintf(t,96,L"%ls",pm[cf.perf]);
        else if(i==10) swprintf(t,96,L"%d Hz",Hz(0));
        else if(b) swprintf(t,96,L"%d %ls",b,L_(L"sn",L"s"));
        else wcscpy(t,L_(L"Başlat",L"Start"));
        Text(h,n[i],x,y,w-vw-4,32,13,0,TXT,DT_LEFT);
        Box(h,x+w-vw,y+2,vw,28,12,on?ACC:LINE); Text(h,t,x+w-vw,y+2,vw,28,13,1,on?RGB(13,15,21):TXT,DT_CENTER);
    }
    swprintf(t,96,L"CPU %ls: %%%d     RAM: %%%d",L_(L"kullanımı",L"usage"),cpuUse,ramUse);
    if(cf.lang) swprintf(t,96,L"CPU usage: %d%%     RAM: %d%%",cpuUse,ramUse);
    Text(h,t,32,376,400,22,14,0,TXT,DT_LEFT);
    Text(h,L"● CPU",580,376,70,22,13,1,ACC,DT_RIGHT); Text(h,L"● GPU",655,376,70,22,13,1,COOL,DT_RIGHT);
    for(int d=0;d<=100;d+=25){ int y=658-d*25/10; swprintf(t,96,L"%d°",d); Text(h,t,28,y-9,32,18,11,0,DIM,DT_RIGHT); Box(h,68,y,660,1,0,LINE); }
    for(int f=0;f<2;f++){
        HGDIOBJ o=Pen(h,3,f?COOL:ACC);
        MoveToEx(h,68,658-Clamp(hist[f][0],0,100)*25/10,0);
        for(int i=1;i<120;i++) LineTo(h,68+i*660/119,658-Clamp(hist[f][i],0,100)*25/10);
        Unpen(h,o);
    }
}
static void SysClick(HWND w,int x,int y){
    int i=-1;
    for(int k=0;k<12;k++) if(x>=IT[k][1]&&x<IT[k][1]+IT[k][3]&&y>=IT[k][2]&&y<IT[k][2]+32) i=IT[k][0];
    if(i<0) return;
    if(i<7){ cf.hold=0; cf.opt[i]=!cf.opt[i]; if(i==O_NIGHT||i==O_IDLE||i==O_LOWBAT) cf.kbUse=1;
        if(i==O_OVL) ShowWindow(ovl,cf.opt[i]?SW_SHOWNOACTIVATE:SW_HIDE); }
    else if(i==7) cf.ns++; else if(i==8) cf.ne++;
    else if(i==9){ cf.perf=(cf.perf+1)%4; chgDirty=1; }
    else if(i==10) Hz(1);
    else boostEnd=boostEnd>GetTickCount64()?0:GetTickCount64()+180000;
    Fix(); Cfg_(1); Apply(); InvalidateRect(w,0,0);
}
static LRESULT CALLBACK OvlProc(HWND w,UINT m,WPARAM wp,LPARAM lp){
    if(m==WM_NCHITTEST) return HTCAPTION;
    if(m==WM_PAINT){ PAINTSTRUCT p; HDC h=BeginPaint(w,&p); RECT r; GetClientRect(w,&r); wchar_t t[48];
        FillRect(h,&r,GetStockObject(BLACK_BRUSH)); SetBkMode(h,TRANSPARENT);
        swprintf(t,48,L"CPU %d°  GPU %d°",temp[0],temp[1]); Text(h,t,0,0,r.right,r.bottom,(int)(15*sc),1,ACC,DT_CENTER);
        EndPaint(w,&p); return 0; }
    return DefWindowProc(w,m,wp,lp);
}
static void Sample(void){
    static ULONGLONG pi, pt; static int n;
    FILETIME i,k,u; GetSystemTimes(&i,&k,&u);
    #define U(f) (((ULONGLONG)(f).dwHighDateTime<<32)|(f).dwLowDateTime)
    ULONGLONG ci=U(i), ctt=U(k)+U(u);
    if(ctt>pt) cpuUse=(int)(100-(ci-pi)*100/(ctt-pt));
    pi=ci; pt=ctt;
    MEMORYSTATUSEX ms={sizeof ms}; GlobalMemoryStatusEx(&ms); ramUse=ms.dwMemoryLoad;
    static int first=1; if(first && temp[0]){ first=0; for(int f=0;f<2;f++) for(int q=0;q<120;q++) hist[f][q]=temp[f]; }
    for(int f=0;f<2;f++) if(temp[f]>peak[f]) peak[f]=temp[f];
    for(int f=0;f<2;f++){ memmove(hist[f],hist[f]+1,119*sizeof(int)); hist[f][119]=temp[f]; }
    if(cf.opt[O_LOG] && ++n%5==0){
        wchar_t p[MAX_PATH]; ExpandEnvironmentStrings(L"%ProgramW6432%\\FXControl",p,MAX_PATH); CreateDirectory(p,0); wcscat(p,L"\\log.csv");
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if(GetFileAttributesEx(p,GetFileExInfoStandard,&fa)&&fa.nFileSizeLow>5000000){ wchar_t q[MAX_PATH+8]; swprintf(q,MAX_PATH+8,L"%ls.old",p); MoveFileEx(p,q,MOVEFILE_REPLACE_EXISTING); }
        FILE *fl=_wfopen(p,L"a"); if(fl){ fseek(fl,0,SEEK_END); if(!ftell(fl)) fputs("time,cpu_c,gpu_c,cpu_rpm,gpu_rpm,cpu_use,ram_use,cpu_fan,gpu_fan\n",fl); } SYSTEMTIME s; GetLocalTime(&s);
        if(fl){ fprintf(fl,"%04d-%02d-%02d %02d:%02d:%02d,%d,%d,%d,%d,%d,%d,%d,%d\n",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute,s.wSecond,temp[0],temp[1],rpm[0],rpm[1],cpuUse,ramUse,duty[0],duty[1]); fclose(fl); }
    }
    if(ovl) InvalidateRect(ovl,0,1);
}
/* ---------- ekran modları (Magnification renk matrisi) ---------- */
static void Visual(void){
    /* doygunluk, kontrast, parlaklık, R, G, B */
    static const float V[9][6]={{1,1,0,1,1,1},{1.1f,1.08f,0,1,1,1},{1.25f,1.08f,.02f,1,1,1},{1.15f,1.1f,0,1,1,1},
      {1.05f,.92f,.08f,1,1,1},{1.15f,1.12f,-.02f,1,.98f,.96f},{.95f,.96f,0,1,.9f,.7f},{1.45f,1.05f,.03f,1,1,1},{0,.9f,.02f,1,.95f,.84f}};
    static int (WINAPI *set)(float*); static int tried;
    if(!tried){ tried=1; HMODULE m=LoadLibrary(L"magnification.dll");
        if(m){ int (WINAPI *init)(void)=(void*)GetProcAddress(m,"MagInitialize");
            if(init&&init()) set=(void*)GetProcAddress(m,"MagSetFullscreenColorEffect"); } }
    if(!set){ failed=1; return; }
    const float *p=V[cf.gv], L[3]={.2126f,.7152f,.0722f}; float a[5][5]={{0}};
    for(int i=0;i<3;i++) for(int j=0;j<3;j++) a[i][j]=((1-p[0])*L[i]+(i==j?p[0]:0))*p[1]*p[3+j];
    for(int j=0;j<3;j++) a[4][j]=(p[2]+(1-p[1])/2)*p[3+j];
    a[3][3]=a[4][4]=1; failed=!set(&a[0][0]);
}
static const wchar_t *GV[]={L"Default",L"Racing",L"Scenery",L"RTS/RPG",L"FPS",L"Cinema",L"Eyecare",L"Vivid",L"E-Reading"};
static void PaintVis(HDC h){
    for(int i=0;i<9;i++){ int x=20+i%3*244, y=64+i/3*207, on=cf.gv==i, hov=mx>=x&&mx<x+232&&my>=y&&my<y+195;
        Box(h,x,y,232,195,22,on?ACC:hov?Mix(CARD,ACC,.14):CARD); Text(h,GV[i],x,y,232,195,24,1,on?RGB(13,15,21):TXT,DT_CENTER); }
    if(failed) Text(h,L_(L"Ekran modu uygulanamadı",L"Could not apply the screen mode"),300,20,320,26,13,0,RED,DT_RIGHT);
}
/* ---------- giriş: sistem kullanımı ---------- */
typedef struct { DWORD st; double v; } PdhVal;
static char gName[64]; static unsigned gClk, gMem, gTemp, gUse[2]; static int gOk, cpuMHz;
static void Monitor(void){
    static int init; static void *q, *ctr; static DWORD base;
    static int (*clk)(void*,int,unsigned*), (*use)(void*,unsigned*), (*tmp)(void*,int,unsigned*);
    static LONG (WINAPI *col)(void*), (WINAPI *get)(void*,DWORD,DWORD*,PdhVal*);
    if(!init){ init=1; DWORD n=sizeof base;
        RegGetValue(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",L"~MHz",RRF_RT_REG_DWORD,0,&base,&n);
        HMODULE m=LoadLibrary(L"pdh.dll");
        if(m){ LONG (WINAPI *op)(void*,DWORD_PTR,void**)=(void*)GetProcAddress(m,"PdhOpenQueryW");
            LONG (WINAPI *add)(void*,const wchar_t*,DWORD_PTR,void**)=(void*)GetProcAddress(m,"PdhAddEnglishCounterW");
            col=(void*)GetProcAddress(m,"PdhCollectQueryData"); get=(void*)GetProcAddress(m,"PdhGetFormattedCounterValue");
            if(op&&add&&col&&get&&!op(0,0,&q)&&add(q,L"\\Processor Information(_Total)\\% Processor Performance",0,&ctr)) ctr=0; }
        }
    if(!nvTried&&eco!=1){ nvTried=1; HMODULE m=LoadLibrary(L"nvml.dll");
        if(m){ nvOff=(void*)GetProcAddress(m,"nvmlShutdown"); int (*ni_)(void)=(void*)GetProcAddress(m,"nvmlInit_v2");
            int (*dv)(unsigned,void**)=(void*)GetProcAddress(m,"nvmlDeviceGetHandleByIndex_v2");
            clk=(void*)GetProcAddress(m,"nvmlDeviceGetClockInfo"); use=(void*)GetProcAddress(m,"nvmlDeviceGetUtilizationRates");
            tmp=(void*)GetProcAddress(m,"nvmlDeviceGetTemperature");
            if(!ni_||!dv||!clk||!use||!tmp||ni_()||dv(0,&nd)) nd=0;
            int (*nm)(void*,char*,unsigned)=(void*)GetProcAddress(m,"nvmlDeviceGetName"); if(nd&&nm) nm(nd,gName,sizeof gName); } }
    PdhVal v; if(ctr&&!col(q)&&!get(ctr,0x200,0,&v)) cpuMHz=(int)(base*v.v/100);
    gOk=nd&&eco!=1&&!clk(nd,0,&gClk)&&!clk(nd,2,&gMem)&&!use(nd,gUse)&&!tmp(nd,0,&gTemp);
}
/* mx, my, tick, ang moved above */
static COLORREF Mix(COLORREF a,COLORREF b,double t){ return RGB(GetRValue(a)+(GetRValue(b)-GetRValue(a))*t,GetGValue(a)+(GetGValue(b)-GetGValue(a))*t,GetBValue(a)+(GetBValue(b)-GetBValue(a))*t); }
static void Grad(HDC h,int x,int y,int w,int ht,COLORREF a,COLORREF b){
    SelectObject(h,GetStockObject(DC_BRUSH));
    for(int i=0;i<w;i+=4){ SetDCBrushColor(h,Mix(a,b,(double)i/w)); PatBlt(h,x+i,y,w-i<4?w-i:4,ht,PATCOPY); }
}
static void Spin(HDC h,int cx,int cy,int r,double a,COLORREF c){
    SelectObject(h,GetStockObject(DC_BRUSH)); SelectObject(h,GetStockObject(NULL_PEN)); SetDCBrushColor(h,c);
    for(int i=0;i<5;i++){ double t=a+i*1.2566; POINT q[3]={{cx,cy},{cx+(int)(r*cos(t)),cy+(int)(r*sin(t))},{cx+(int)(r*cos(t+.75)),cy+(int)(r*sin(t+.75))}}; Polygon(h,q,3); }
    Box(h,cx-4,cy-4,8,8,8,TXT);
}
static void Icon(HDC h,const wchar_t *g,int x,int y,int w,int ht,int size,COLORREF c){ face=L"Segoe Fluent Icons"; Text(h,g,x,y,w,ht,size,0,c,DT_CENTER); face=L"Segoe UI"; }
static void Logo(HDC h,int x,int y,int sz){
    static struct { int px; HBITMAP b; } c[4]; static int n;
    XFORM t,one={1,0,0,1,0,0}; GetWorldTransform(h,&t);
    int px=(int)(sz*t.eM11+.5f), X=(int)(x*t.eM11+t.eDx), Y=(int)(y*t.eM22+t.eDy), i=0;
    if(px<1||px>256) return;
    while(i<n&&c[i].px!=px) i++;
    if(i==n){
        HICON ic=(HICON)LoadImage(GetModuleHandle(0),MAKEINTRESOURCE(1),IMAGE_ICON,256,256,0); ICONINFO ii;
        if(!ic||!GetIconInfo(ic,&ii)) return;
        static DWORD src[256*256]; DWORD *dst=0;
        BITMAPINFO bi={{sizeof(BITMAPINFOHEADER),256,-256,1,32,BI_RGB}};
        HDC sd=GetDC(0); GetDIBits(sd,ii.hbmColor,0,256,src,&bi,DIB_RGB_COLORS);
        bi.bmiHeader.biWidth=px; bi.bmiHeader.biHeight=-px;
        HBITMAP b=CreateDIBSection(sd,&bi,DIB_RGB_COLORS,(void**)&dst,0,0); ReleaseDC(0,sd);
        DeleteObject(ii.hbmColor); DeleteObject(ii.hbmMask); DestroyIcon(ic);
        if(!b) return;
        for(int v=0;v<px;v++) for(int u=0;u<px;u++){
            int x0=u*256/px, x1=(u+1)*256/px, y0=v*256/px, y1=(v+1)*256/px; unsigned A=0,R=0,G=0,B=0,k=0;
            for(int q=y0;q<y1;q++) for(int p=x0;p<x1;p++){ DWORD s=src[q*256+p]; unsigned a=s>>24;
                A+=a; R+=((s>>16)&255)*a/255; G+=((s>>8)&255)*a/255; B+=(s&255)*a/255; k++; }
            dst[v*px+u]=(A/k)<<24|(R/k)<<16|(G/k)<<8|(B/k);
        }
        if(n==4){ DeleteObject(c[0].b); i=0; } else n++;
        c[i].px=px; c[i].b=b;
    }
    HDC m=CreateCompatibleDC(h); HGDIOBJ o=SelectObject(m,c[i].b); BLENDFUNCTION bf={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    SetWorldTransform(h,&one); GdiAlphaBlend(h,X,Y,px,px,m,0,0,px,px,bf); SetWorldTransform(h,&t);
    SelectObject(m,o); DeleteDC(m);
}
static void Section(HDC h,const wchar_t *t,int y){
    Box(h,22,y+4,5,18,5,ACC);
    Text(h,t,36,y,400,26,17,1,TXT,DT_LEFT);
}
static void Row(HDC h,int x,int y,const wchar_t *k,const wchar_t *v,double pct){
    static float sm[16]; int id=((x>200)*8+(y-180)/34)&15;
    sm[id]+=((float)(pct<0?0:pct>1?1:pct)-sm[id])*.2f; int w=(int)(340*sm[id]);
    COLORREF c=y<320?(x<200?RGB(255,128,48):RGB(70,200,110)):(x<200?RGB(40,180,255):RGB(170,100,255));
    Text(h,k,x,y,180,24,14,0,DIM,DT_LEFT); Text(h,v,x+140,y,200,24,14,1,TXT,DT_RIGHT);
    Box(h,x,y+25,340,6,6,LINE);
    if(w>5) Box(h,x,y+25,w,6,6,c);
}
static const wchar_t *PM[4][2]={{L"Windows",L"Windows"},{L"Sessiz",L"Silent"},{L"Performans",L"Performance"},{L"Turbo",L"Turbo"}};
static DWORD WINAPI GpuThread(void *p){
    DWORD off=(DWORD)(INT_PTR)p; int ok=Devs(0x00090020,(BYTE*)&off,4);
    Sleep(2000); int r=Dsts(0x00090020); if(r>=0) eco=r;
    failed=!ok; gpuBusy=0; return 0;
}
static void SetGpu(int off){
    if(off&&Dsts(0x00090016)==0){ failed=1; return; } /* MUX doğrudan dGPU'daysa kapatma */
    gpuBusy=1;
    if(off){ eco=1; if(nd&&nvOff) nvOff(); nd=0; nvTried=0; gOk=0; } /* kendi NVML bağlantımızı bırak */
    CloseHandle(CreateThread(0,0,GpuThread,(void*)(INT_PTR)off,0,0));
}
static void PaintHome(HDC h){
    wchar_t v[64], gpu[64]=L"";
    static wchar_t cpu[96]; static int cpuInit;
    if(!cpuInit){ cpuInit=1; DWORD n=sizeof cpu; RegGetValue(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",L"ProcessorNameString",RRF_RT_REG_SZ,0,cpu,&n); }
    MultiByteToWideChar(CP_UTF8,0,gName,-1,gpu,64);
    for(int i=0;i<2;i++){ Box(h,10+i*378,138,362,178,18,CARD); Box(h,10+i*378,320,362,116,18,CARD); }
    if(eco>=0){ Box(h,10,490,740,90,18,CARD); Box(h,10,586,740,76,18,CARD); }
    else Box(h,10,496,740,156,18,CARD);
    Box(h,10,52,740,56,18,Mix(CARD,ACC,.14)); Box(h,10,66,5,28,5,ACC);
    Text(h,L"ASUS TUF GAMING F15",24,54,600,30,23,1,TXT,DT_LEFT);
    swprintf(v,64,L"%.60ls",cpu); Text(h,v,24,83,430,20,12,0,DIM,DT_LEFT); Text(h,gpu,450,83,288,20,12,1,ACC,DT_RIGHT);
    for(int f=0;f<2;f++) Spin(h,682+f*40,69,12,ang[f],ACC);
    Section(h,L_(L"Sistem Kullanımı",L"System Usage"),112);
    Text(h,L_(L"İşlemci",L"CPU"),20,142,340,36,28,0,TXT,DT_LEFT); Text(h,L"GPU",400,142,340,36,28,0,TXT,DT_LEFT);
    const wchar_t *ck=L_(L"Sıklık",L"Clock"), *uk=L_(L"Kullanım",L"Usage"), *tk=L_(L"Sıcaklık",L"Temperature");
    swprintf(v,64,L"%d MHz",cpuMHz); Row(h,20,180,ck,v,cpuMHz/4500.0);
    swprintf(v,64,L"%d %%",cpuUse); Row(h,20,214,uk,v,cpuUse/100.0);
    swprintf(v,64,L"%d °C",temp[0]); Row(h,20,248,tk,v,temp[0]/100.0);
    if(gOk) swprintf(v,64,L"%u MHz",gClk); else wcscpy(v,L"--"); Row(h,400,180,ck,v,gOk?gClk/2100.0:0);
    if(gOk) swprintf(v,64,L"%u %%",gUse[0]); Row(h,400,214,uk,v,gOk?gUse[0]/100.0:0);
    if(gOk) swprintf(v,64,L"%u MHz",gMem); Row(h,400,248,L_(L"Bellek Frekansı",L"Memory Clock"),v,gOk?gMem/7000.0:0);
    if(gOk) swprintf(v,64,L"%u °C",gTemp); Row(h,400,282,tk,v,gOk?gTemp/100.0:0);
    Text(h,L"Fan",20,320,340,36,28,0,TXT,DT_LEFT); Text(h,L_(L"Bellek",L"Memory"),400,320,340,36,28,0,TXT,DT_LEFT);
    for(int f=0;f<2;f++){ swprintf(v,64,L"%d RPM",rpm[f]); Row(h,20,360+f*34,f?L_(L"GPU Fanı",L"GPU Fan"):L_(L"CPU Fanı",L"CPU Fan"),v,rpm[f]/6000.0); }
    static double tot=0, fr=0; static ULONGLONG diskTm;
    if(GetTickCount64()-diskTm>10000||!tot){
        diskTm=GetTickCount64(); tot=fr=0; wchar_t d[]=L"C:\\";
        for(;d[0]<=L'Z';d[0]++){ ULARGE_INTEGER a,t,z; if(GetDriveType(d)==DRIVE_FIXED&&GetDiskFreeSpaceEx(d,&a,&t,&z)){ tot+=t.QuadPart/1073741824.0; fr+=z.QuadPart/1073741824.0; } }
    }
    swprintf(v,64,L"%.1f / %.1f GB",tot-fr,tot); Row(h,400,360,L_(L"Depolama",L"Storage"),v,tot?(tot-fr)/tot:0);
    MEMORYSTATUSEX ms={sizeof ms}; GlobalMemoryStatusEx(&ms);
    swprintf(v,64,L"%.1f / %.1f GB",(ms.ullTotalPhys-ms.ullAvailPhys)/1073741824.0,ms.ullTotalPhys/1073741824.0);
    Row(h,400,394,L"RAM",v,ms.dwMemoryLoad/100.0);
    Section(h,L_(L"Çalışma Modu",L"Operating Mode"),eco<0?464:460);
    static const wchar_t *G[]={L"\xF0E2",L"\xE708",L"\xEC4A",L"\xE945"};
    static const COLORREF MC[]={RGB(60,150,255),RGB(60,200,120),RGB(255,140,40),RGB(240,70,90)};
    if(eco<0){
        for(int i=0;i<4;i++){ int x=20+i*182, y=506, bh=136, bw=174, on=cf.perf==i, hov=mx>=x&&mx<x+bw&&my>=y&&my<y+bh;
            if(on) Box(h,x,y,bw,bh,16,Mix(CARD,MC[i],.28+.10*sin(tick*.12)));
            else if(hov) Box(h,x,y,bw,bh,16,Mix(CARD,MC[i],.14));
            else Box(h,x,y,bw,bh,16,Mix(CARD,BG,.35));
            Box(h,x+(on||hov?0:42),y+bh-4,on||hov?bw:bw-84,on?4:2,2,MC[i]);
            Icon(h,G[i],x,hov?y+24:y+28,bw,44,hov?38:34,MC[i]); Text(h,PM[i][cf.lang],x,y+84,bw,28,16,on,on?TXT:DIM,DT_CENTER); }
    } else {
        for(int i=0;i<4;i++){ int x=20+i*180, on=cf.perf==i, hov=mx>=x&&mx<x+180&&my>=494&&my<575;
            if(on) Box(h,x,494,180,80,16,Mix(CARD,MC[i],.28+.10*sin(tick*.12)));
            else if(hov) Box(h,x,494,180,80,16,Mix(CARD,MC[i],.14));
            Box(h,x+(on||hov?0:50),574,on||hov?180:80,on?4:2,2,MC[i]);
            Icon(h,G[i],x,hov?499:502,180,36,hov?32:28,MC[i]); Text(h,PM[i][cf.lang],x,542,180,24,15,on,on?TXT:DIM,DT_CENTER); }
        Text(h,L_(L"Ekran kartı (dGPU)",L"Graphics (dGPU)"),20,592,180,44,15,1,TXT,DT_LEFT);
        for(int i=0;i<2;i++){ int x=200+i*270, on=eco==i;
            Box(h,x,592,264,44,14,on?ACC:LINE);
            Text(h,gpuBusy&&on?L"…":i?(armed?L_(L"Onaylamak için tekrar tıkla",L"Click again to confirm"):L_(L"Eco (dGPU kapalı)",L"Eco (dGPU off)")):L_(L"Standart",L"Standard"),x,592,264,44,14,1,on?RGB(18,18,18):TXT,DT_CENTER); }
    }
    if(armed) Text(h,L_(L"Önce oyunları kapat. HDMI’ya bağlı ekran kararabilir.",L"Close games first. An HDMI display may go dark."),20,646,720,24,13,0,RED,DT_CENTER);
    else if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),20,646,720,24,13,0,RED,DT_CENTER);
}
/* MinGW başlığında C arayüzü eksik: yalnızca gereken yöntemler */
typedef struct Meter Meter;
struct Meter { struct { void *qi, *addref; ULONG (WINAPI *Release)(Meter*); HRESULT (WINAPI *GetPeakValue)(Meter*,float*); } *lpVtbl; };
typedef struct EpVol EpVol;
struct EpVol { struct { void *qi,*addref; ULONG (WINAPI *Release)(EpVol*); void *m[11]; HRESULT (WINAPI *SetMute)(EpVol*,BOOL,const GUID*); HRESULT (WINAPI *GetMute)(EpVol*,BOOL*); } *lpVtbl; };
static void MuteMic(void){
    static const GUID CL={0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}},
        IE={0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}},
        IV={0x5CDF2C82,0x841E,0x4546,{0x97,0x22,0x0C,0xF7,0x40,0x78,0x22,0x9A}};
    CoInitialize(0); IMMDeviceEnumerator *en=0; IMMDevice *d=0; EpVol *ev=0;
    if(!CoCreateInstance(&CL,0,CLSCTX_ALL,&IE,(void**)&en)){
        if(!en->lpVtbl->GetDefaultAudioEndpoint(en,eCapture,eCommunications,&d)){
            if(!d->lpVtbl->Activate(d,&IV,CLSCTX_ALL,0,(void**)&ev)){
                BOOL m=0; if(!ev->lpVtbl->GetMute(ev,&m)) ev->lpVtbl->SetMute(ev,!m,0);
                ev->lpVtbl->Release(ev);
            }
            d->lpVtbl->Release(d);
        }
        en->lpVtbl->Release(en);
    }
}
static HWAVEIN micIn; static WAVEHDR micH[2]; static short micBuf[2][320]; static float micLvl;
static float MicPeak(int on){
    if(!on){
        if(micIn){ waveInReset(micIn); for(int i=0;i<2;i++) waveInUnprepareHeader(micIn,&micH[i],sizeof(WAVEHDR));
            waveInClose(micIn); micIn=0; micLvl=0; }
        return 0;
    }
    if(!micIn){
        WAVEFORMATEX wf={WAVE_FORMAT_PCM,1,16000,32000,2,16,0};
        UINT devId=cf.micDev>0?(UINT)(cf.micDev-1):WAVE_MAPPER;
        if(waveInOpen(&micIn,devId,&wf,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR){
            if(devId==WAVE_MAPPER||waveInOpen(&micIn,WAVE_MAPPER,&wf,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR){ micIn=0; return 0; }
        }
        for(int i=0;i<2;i++){ memset(&micH[i],0,sizeof(WAVEHDR)); micH[i].lpData=(LPSTR)micBuf[i]; micH[i].dwBufferLength=sizeof micBuf[i];
            waveInPrepareHeader(micIn,&micH[i],sizeof(WAVEHDR)); waveInAddBuffer(micIn,&micH[i],sizeof(WAVEHDR)); }
        waveInStart(micIn);
    }
    for(int i=0;i<2;i++) if(micH[i].dwFlags&WHDR_DONE){
        int pk=0, cnt=micH[i].dwBytesRecorded/2;
        for(int s=0;s<cnt;s++){ int v=micBuf[i][s]; if(v<0) v=-v; if(v>pk) pk=v; }
        float cur=pk/32768.0f; cur=sqrtf(cur)*1.5f; if(cur>1.f) cur=1.f;
        micLvl=cur>micLvl?cur:micLvl*.75f+cur*.25f;
        waveInAddBuffer(micIn,&micH[i],sizeof(WAVEHDR));
    }
    return micLvl;
}
static float AudioPeak(void){
    static const GUID CL={0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}},
        IE={0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}},
        IM={0xC02216F6,0x8C67,0x4B5B,{0x9D,0x00,0xD0,0x08,0xE7,0x3E,0x00,0x64}};
    static Meter *mt; static ULONGLONG tm; static int init; float p=0;
    if(!init){ init=1; CoInitialize(0); }
    if(spkReset){ spkReset=0; if(mt){ mt->lpVtbl->Release(mt); mt=0; } }
    if(!mt){ IMMDeviceEnumerator *en=0; IMMDevice *d=0;
        if(!CoCreateInstance(&CL,0,CLSCTX_ALL,&IE,(void**)&en)){
            if(cf.spkDev>0){ IMMDeviceCollection *col=0;
                if(!en->lpVtbl->EnumAudioEndpoints(en,eRender,DEVICE_STATE_ACTIVE,&col)){
                    col->lpVtbl->Item(col,(UINT)(cf.spkDev-1),&d); col->lpVtbl->Release(col);
                }
            }
            if(!d) en->lpVtbl->GetDefaultAudioEndpoint(en,eRender,eConsole,&d);
            if(d){ d->lpVtbl->Activate(d,&IM,CLSCTX_ALL,0,(void**)&mt); d->lpVtbl->Release(d); }
            en->lpVtbl->Release(en); } }
    if(mt && mt->lpVtbl->GetPeakValue(mt,&p)){ mt->lpVtbl->Release(mt); mt=0; }
    if(mt && GetTickCount64()-tm>5000){ tm=GetTickCount64(); mt->lpVtbl->Release(mt); mt=0; } /* aygıt değişimi */
    return p;
}
/* 5 gökkuşağı, 6 alev, 7 polis, 8 CPU yükü, 9 pil, 10 sese duyarlı, 11 ekran; kalıcı yazmadan (0xB3) */
static void ScreenColor(int *r,int *g,int *b){
    static HDC mdc; static HBITMAP mbmp; static DWORD *bits; static ULONGLONG last; static float sr,sg,sb;
    ULONGLONG now=GetTickCount64();
    if(!mdc){
        BITMAPINFO bi={{sizeof(BITMAPINFOHEADER),16,-9,1,32,BI_RGB}};
        HDC s=GetDC(0); mdc=CreateCompatibleDC(s); mbmp=CreateDIBSection(s,&bi,DIB_RGB_COLORS,(void**)&bits,0,0);
        if(mbmp) SelectObject(mdc,mbmp); ReleaseDC(0,s);
    }
    if(mdc&&bits&&now-last>=100){
        last=now; HDC s=GetDC(0); int sw=GetSystemMetrics(SM_CXSCREEN), sh=GetSystemMetrics(SM_CYSCREEN);
        SetStretchBltMode(mdc,HALFTONE); StretchBlt(mdc,0,0,16,9,s,0,0,sw,sh,SRCCOPY); ReleaseDC(0,s);
        double wr=0,wg=0,wb=0,wt=0,satSum=0;
        for(int i=0;i<144;i++){
            DWORD px=bits[i]; int pr=(px>>16)&255, pg=(px>>8)&255, pb=px&255;
            int mx=pr>pg?(pr>pb?pr:pb):(pg>pb?pg:pb), mn=pr<pg?(pr<pb?pr:pb):(pg<pb?pg:pb);
            double w=16.0+(mx-mn)*2.2; wr+=pr*w; wg+=pg*w; wb+=pb*w; wt+=w; satSum+=(mx-mn);
        }
        if(wt>0){
            float tr=(float)(wr/wt), tg=(float)(wg/wt), tb=(float)(wb/wt);
            float mx=tr>tg?(tr>tb?tr:tb):(tg>tb?tg:tb);
            if(mx>1.f){
                if(cf.scrDim){
                    float dom=(float)(satSum/(144.0*180.0)); if(dom>1.f) dom=1.f;
                    float lum=mx/255.f;
                    float k=.18f+.82f*(dom*.65f+lum*.35f); if(k>1.f) k=1.f;
                    float sc=255.f*k/mx; tr*=sc; tg*=sc; tb*=sc;
                } else {
                    float sc=255.f/mx; tr*=sc; tg*=sc; tb*=sc;
                }
            }
            float sp=cf.spd==0?.18f:cf.spd==1?.42f:.75f;
            sr+=(tr-sr)*sp; sg+=(tg-sg)*sp; sb+=(tb-sb)*sp;
        }
    }
    *r=Clamp((int)sr,0,255); *g=Clamp((int)sg,0,255); *b=Clamp((int)sb,0,255);
}
static void CursorColor(int *r,int *g,int *b){
    static HDC mdc; static HBITMAP mbmp; static DWORD *bits; static ULONGLONG last; static float sr,sg,sb;
    ULONGLONG now=GetTickCount64();
    if(!mdc){
        BITMAPINFO bi={{sizeof(BITMAPINFOHEADER),5,-5,1,32,BI_RGB}};
        HDC s=GetDC(0); mdc=CreateCompatibleDC(s); mbmp=CreateDIBSection(s,&bi,DIB_RGB_COLORS,(void**)&bits,0,0);
        if(mbmp) SelectObject(mdc,mbmp); ReleaseDC(0,s);
    }
    if(mdc&&bits&&now-last>=60){
        last=now; POINT pt; GetCursorPos(&pt);
        HDC s=GetDC(0); BitBlt(mdc,0,0,5,5,s,pt.x-2,pt.y-2,SRCCOPY); ReleaseDC(0,s);
        int sr2=0,sg2=0,sb2=0;
        for(int i=0;i<25;i++){ DWORD px=bits[i]; sr2+=(px>>16)&255; sg2+=(px>>8)&255; sb2+=px&255; }
        sr+=(sr2/25.f-sr)*.55f; sg+=(sg2/25.f-sg)*.55f; sb+=(sb2/25.f-sb)*.55f;
    }
    *r=Clamp((int)sr,0,255); *g=Clamp((int)sg,0,255); *b=Clamp((int)sb,0,255);
}
static void Keys(const BYTE *k);
static void RunCamAct(int act,int dir){
    if(act==1){ cf.fx=(cf.fx+(dir>0?1:12))%13; cf.pulse=cf.fx==10?(cf.pulse?cf.pulse:1):0; cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==2){ cf.br=Clamp(cf.br+(dir>0?1:-1),0,3); cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==3){ cf.audioMode=(cf.audioMode+(dir>0?1:5))%6; cf.fx=10; if(!cf.pulse) cf.pulse=1; cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==4){ cf.perf=(cf.perf+(dir>0?1:3))%4; chgDirty=1; Cfg_(1); Apply(); }
    else if(act==5){ cf.mode=(cf.mode+(dir>0?1:6))%7; cf.hold=1; fault=0; Cfg_(1); Apply(); }
    else if(act==6){ BYTE k[3]={dir>0?VK_VOLUME_UP:VK_VOLUME_DOWN}; Keys(k); }
    else if(act==7){ Hz(1); }
}
static DWORD WINAPI CamThread(void *p){
    (void)p;
    static const GUID gSrcType={0xc60ac5fe,0x252a,0x478f,{0xa0,0xef,0xbc,0x8f,0xa5,0xf7,0xca,0xd3}},
        gVidCap={0x8ac3587a,0x4ae7,0x42d8,{0x99,0xe0,0x0a,0x60,0x13,0xee,0xf9,0x0f}},
        gVidProc={0xfb394f3d,0xccf1,0x42ee,{0xbb,0xb3,0xf9,0xb8,0x45,0xd5,0x68,0x1d}},
        gMajType={0x48eba18e,0xf8c9,0x4687,{0xbf,0x11,0x0a,0x74,0xc9,0xf9,0x6a,0x8f}},
        gSubType={0xf7e34c9a,0x42e8,0x4714,{0xb7,0x4b,0xcb,0x29,0xd7,0x2c,0x35,0xe5}},
        gFrmSize={0x1652c33d,0xd6b2,0x4012,{0xb8,0x34,0x72,0x03,0x08,0x49,0xa3,0x7d}},
        gVid={0x73646976,0x0000,0x0010,{0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71}},
        gRgb32={0x00000016,0x0000,0x0010,{0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71}},
        gSrcIid={0x279a808d,0xaec7,0x40c8,{0x9c,0x6b,0xa6,0xb4,0x92,0xc7,0x8a,0x66}};
    HMODULE mPlat=LoadLibrary(L"mfplat.dll"), mMf=LoadLibrary(L"mf.dll"), mRw=LoadLibrary(L"mfreadwrite.dll");
    HRESULT (WINAPI *mfStart)(ULONG,DWORD)=mPlat?(void*)GetProcAddress(mPlat,"MFStartup"):0;
    HRESULT (WINAPI *mfStop)(void)=mPlat?(void*)GetProcAddress(mPlat,"MFShutdown"):0;
    HRESULT (WINAPI *mfAttr)(IMFAttributes**,UINT32)=mPlat?(void*)GetProcAddress(mPlat,"MFCreateAttributes"):0;
    HRESULT (WINAPI *mfType)(IMFMediaType**)=mPlat?(void*)GetProcAddress(mPlat,"MFCreateMediaType"):0;
    HRESULT (WINAPI *mfEnum)(IMFAttributes*,IMFActivate***,UINT32*)=mMf?(void*)GetProcAddress(mMf,"MFEnumDeviceSources"):0;
    HRESULT (WINAPI *mfReader)(IMFMediaSource*,IMFAttributes*,IMFSourceReader**)=mRw?(void*)GetProcAddress(mRw,"MFCreateSourceReaderFromMediaSource"):0;
    if(!mfStart||!mfStop||!mfAttr||!mfType||!mfEnum||!mfReader){ camSt=-1; if(mainW) InvalidateRect(mainW,0,0); return 0; }
    CoInitializeEx(0,COINIT_MULTITHREADED);
    if(FAILED(mfStart(MF_VERSION,1))){ camSt=-1; if(mainW) InvalidateRect(mainW,0,0); CoUninitialize(); return 0; }
    IMFAttributes *ea=0, *ra=0; IMFActivate **devs=0; UINT32 nDev=0;
    IMFMediaSource *src=0; IMFSourceReader *rdr=0; IMFMediaType *mt=0, *curMt=0;
    int cw=640, ch=480;
    if(SUCCEEDED(mfAttr(&ea,1))&&SUCCEEDED(ea->lpVtbl->SetGUID(ea,&gSrcType,&gVidCap))&&SUCCEEDED(mfEnum(ea,&devs,&nDev))&&nDev>0){
        UINT32 ci=(UINT32)Clamp(cf.camDev,0,(int)nDev-1);
        if(SUCCEEDED(devs[ci]->lpVtbl->ActivateObject(devs[ci],&gSrcIid,(void**)&src))){
            if(SUCCEEDED(mfAttr(&ra,1))) ra->lpVtbl->SetUINT32(ra,&gVidProc,TRUE);
            if(SUCCEEDED(mfReader(src,ra,&rdr))){
                if(SUCCEEDED(mfType(&mt))){
                    mt->lpVtbl->SetGUID(mt,&gMajType,&gVid);
                    mt->lpVtbl->SetGUID(mt,&gSubType,&gRgb32);
                    rdr->lpVtbl->SetCurrentMediaType(rdr,MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,mt);
                    mt->lpVtbl->Release(mt);
                }
                if(SUCCEEDED(rdr->lpVtbl->GetCurrentMediaType(rdr,MF_SOURCE_READER_FIRST_VIDEO_STREAM,&curMt))){
                    UINT64 fsz=0;
                    if(SUCCEEDED(curMt->lpVtbl->GetUINT64(curMt,&gFrmSize,&fsz))){ cw=(int)(fsz>>32); ch=(int)(fsz&0xFFFFFFFF); }
                    curMt->lpVtbl->Release(curMt);
                }
            }
        }
    }
    if(devs){ for(UINT32 i=0;i<nDev;i++) devs[i]->lpVtbl->Release(devs[i]); CoTaskMemFree(devs); }
    if(ea) ea->lpVtbl->Release(ea); if(ra) ra->lpVtbl->Release(ra);
    if(!rdr||cw<=0||ch<=0){
        if(rdr) rdr->lpVtbl->Release(rdr); if(src){ src->lpVtbl->Shutdown(src); src->lpVtbl->Release(src); }
        camSt=-1; mfStop(); CoUninitialize(); if(mainW) InvalidateRect(mainW,0,0); return 0;
    }
    camSt=1; if(mainW) InvalidateRect(mainW,0,0);
    BYTE prev[192]; int hasPrev=0, moving=0; float ax=0, ay=0, pcx=0, pcy=0; ULONGLONG cool=0, startMs=0;
    while(camRun){
        DWORD si=0, fl=0; LONGLONG ts=0; IMFSample *smp=0;
        HRESULT hr=rdr->lpVtbl->ReadSample(rdr,MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,&si,&fl,&ts,&smp);
        if(FAILED(hr)) break;
        if(smp){
            IMFMediaBuffer *buf=0;
            if(SUCCEEDED(smp->lpVtbl->ConvertToContiguousBuffer(smp,&buf))){
                BYTE *data=0; DWORD len=0;
                if(SUCCEEDED(buf->lpVtbl->Lock(buf,&data,0,&len))&&len>=(DWORD)(cw*ch*4)){
                    BYTE cur[192]; int stride=cw*4, cnt=0; float sx=0, sy=0;
                    for(int gy=0;gy<12;gy++){ int py=gy*ch/12;
                        for(int gx=0;gx<16;gx++){ int px=gx*cw/16, idx=py*stride+px*4;
                            int lum=(data[idx]+data[idx+1]+data[idx+2])/3, k=gy*16+gx;
                            cur[k]=(BYTE)lum;
                            if(hasPrev&&abs((int)cur[k]-(int)prev[k])>24){ cnt++; sx+=gx; sy+=gy; }
                            prev[k]=cur[k];
                        }
                    }
                    hasPrev=1;
                    ULONGLONG now=GetTickCount64();
                    if(cnt>=8&&cnt<=110&&now>cool){
                        float cx=sx/cnt, cy=sy/cnt;
                        if(!moving||now-startMs>420){ ax=pcx=cx; ay=pcy=cy; startMs=now; moving=1; }
                        else {
                            float dx=cx-ax, dy=cy-ay, vx=fabsf(cx-pcx), vy=fabsf(cy-pcy);
                            pcx=cx; pcy=cy;
                            if(fabsf(dx)>3.0f&&vx>0.45f&&fabsf(dx)>fabsf(dy)*1.4f){
                                int dir=dx>0?-1:1;
                                wcscpy(camDbg,dir>0?L" (▶)":L" (◀)");
                                if(mainW) PostMessage(mainW,WM_APP+3,cf.camLR,(LPARAM)dir);
                                cool=now+5000; moving=0;
                            } else if(fabsf(dy)>2.3f&&vy>0.35f&&fabsf(dy)>fabsf(dx)*1.4f){
                                int dir=dy<0?1:-1;
                                wcscpy(camDbg,dir>0?L" (▲)":L" (▼)");
                                if(mainW) PostMessage(mainW,WM_APP+3,cf.camUD,(LPARAM)dir);
                                cool=now+5000; moving=0;
                            }
                        }
                    } else moving=0;
                    buf->lpVtbl->Unlock(buf);
                }
                buf->lpVtbl->Release(buf);
            }
            smp->lpVtbl->Release(smp);
        }
    }
    rdr->lpVtbl->Release(rdr);
    if(src){ src->lpVtbl->Shutdown(src); src->lpVtbl->Release(src); }
    camSt=0; camDbg[0]=0; mfStop(); CoUninitialize();
    return 0;
}
static void CamToggle(HWND w,int on){
    (void)w;
    if(!on){
        camRun=0;
        if(camTh){ WaitForSingleObject(camTh,2000); CloseHandle(camTh); camTh=0; }
        camSt=0; camDbg[0]=0; return;
    }
    if(camTh) return;
    camSt=0; camDbg[0]=0; camRun=1;
    camTh=CreateThread(0,0,CamThread,0,0,0);
}
static void HueRgb(int hue,int *r,int *g,int *b){
    hue=(hue%768+768)%768; int t=hue%256;
    if(hue<256){ *r=255-t; *g=t; *b=0; } else if(hue<512){ *r=0; *g=255-t; *b=t; } else { *r=t; *g=0; *b=255-t; }
}
static void KbTick(void){
    static unsigned n; static int hue, pHue, beat; static float prevP; n++;
    int aud=cf.pulse||cf.fx==10, useMic=cf.pulse==2;
    int micOn=cf.kbUse&&cf.br&&kbState!=1&&kbState!=2&&aud&&useMic;
    if(!micOn) MicPeak(0);
    if(!cf.kbUse||(cf.fx<5&&!cf.pulse)||!cf.br||kbState==1||kbState==2) { kbLast=0; return; }
    int sp=cf.spd+1, r=0,g=0,b=0, v=0; SYSTEM_POWER_STATUS ps={0};
    if(aud){
        float p=useMic?MicPeak(1):AudioPeak();
        if(cf.audioMode==1){ hue=(hue+4+(int)(p*28))%768; HueRgb(hue,&r,&g,&b); float k=.14f+.86f*p; r=(int)(r*k); g=(int)(g*k); b=(int)(b*k); }
        else if(cf.audioMode==2){ float k=.18f+.82f*p;
            if(p<0.35f){ r=0; g=(int)(255*k); b=(int)(40*k); }
            else if(p<0.70f){ r=(int)(255*k); g=(int)(210*(1.f-(p-.35f)/.45f)*k); b=0; }
            else { r=255; g=0; b=(int)(30*p); } }
        else if(cf.audioMode==3){ float k=.18f+.82f*p;
            if(p<0.35f){ r=0; g=(int)(130*k); b=(int)(255*k); }
            else if(p<0.70f){ r=(int)(190*k); g=(int)(40*k); b=(int)(255*k); }
            else { r=255; g=(int)(150*p); b=(int)(50*p); } }
        else if(cf.audioMode==4){ if(p>0.22f&&prevP<=0.22f) pHue=(pHue+137+rand()%120)%768;
            HueRgb(pHue,&r,&g,&b); float k=.08f+.92f*p; r=(int)(r*k); g=(int)(g*k); b=(int)(b*k); }
        else if(cf.audioMode==5){ if(p>0.18f&&prevP<=0.18f) beat=(beat+1)%3;
            if(p>0.18f){ if(beat==0){ r=255; g=0; b=40; } else if(beat==1){ r=0; g=220; b=255; } else { r=255; g=220; b=0; } r=(int)(r*p); g=(int)(g*p); b=(int)(b*p); }
            else { r=cf.rgb[0]/16; g=cf.rgb[1]/16; b=cf.rgb[2]/16; } }
        else { float k=.05f+.95f*p; r=(int)(cf.rgb[0]*k); g=(int)(cf.rgb[1]*k); b=(int)(cf.rgb[2]*k); }
        prevP=p;
    }
    else if(cf.fx==12){ CursorColor(&r,&g,&b); }
    else if(cf.fx==11){ ScreenColor(&r,&g,&b); }
    else if(cf.fx==5){ HueRgb(n*sp*4,&r,&g,&b); }
    else if(cf.fx==6){ r=255; g=40+rand()%110; }
    else if(cf.fx==7){ if((n/(5-sp))&1) r=255; else b=255; }
    else { if(cf.fx==8) v=cpuUse; else { GetSystemPowerStatus(&ps); v=ps.BatteryLifePercent>100?100:100-ps.BatteryLifePercent; }
        r=Clamp(v*51/10,0,255); g=Clamp((100-v)*51/10,0,255); } /* yeşilden kırmızıya */
    DWORD col=0x1000000|RGB(r,g,b); if(col==kbLast) return; kbLast=col;
    BYTE c[6]={0xB3,0,(BYTE)r,(BYTE)g,(BYTE)b,0xEB};
    if(!Devs(0x00100056,c,6)) Devs(0x0010005A,c,6);
}
/* ---------- Kontrol sekmesi: pil, parlaklık, ses, tuşlar, Wi-Fi ---------- */
static int bright=-1, wifiN; static struct { wchar_t name[256]; int sig, saved, on; } wifi[4]; static GUID wifiIf;
static void Bright(int delta){
    HANDLE l=CreateFile(L"\\\\.\\LCD",GENERIC_READ|GENERIC_WRITE,3,0,OPEN_EXISTING,0,0);
    if(l==INVALID_HANDLE_VALUE){ bright=-1; return; }
    BYTE b[3]={0}; DWORD n=0; SYSTEM_POWER_STATUS ps={0}; GetSystemPowerStatus(&ps);
    if(DeviceIoControl(l,0x230498,0,0,b,3,&n,0)){
        bright=ps.ACLineStatus?b[1]:b[2];
        if(delta){ bright=Clamp(bright+delta,0,100); b[0]=3; b[1]=b[2]=bright; DeviceIoControl(l,0x23049C,b,3,0,0,&n,0); }
    } else bright=-1;
    CloseHandle(l);
}
/* connect<0: yalnızca listele; yoksa kayıtlı profille bağlan */
static void Wifi(int connect){
    HMODULE m=LoadLibrary(L"wlanapi.dll"); if(!m) return;
    DWORD (WINAPI *open)(DWORD,void*,DWORD*,HANDLE*)=(void*)GetProcAddress(m,"WlanOpenHandle");
    DWORD (WINAPI *ifs)(HANDLE,void*,WLAN_INTERFACE_INFO_LIST**)=(void*)GetProcAddress(m,"WlanEnumInterfaces");
    DWORD (WINAPI *nets)(HANDLE,const GUID*,DWORD,void*,WLAN_AVAILABLE_NETWORK_LIST**)=(void*)GetProcAddress(m,"WlanGetAvailableNetworkList");
    DWORD (WINAPI *con)(HANDLE,const GUID*,const WLAN_CONNECTION_PARAMETERS*,void*)=(void*)GetProcAddress(m,"WlanConnect");
    DWORD (WINAPI *cls)(HANDLE,void*)=(void*)GetProcAddress(m,"WlanCloseHandle");
    void (WINAPI *fre)(void*)=(void*)GetProcAddress(m,"WlanFreeMemory");
    HANDLE c; DWORD ver; WLAN_INTERFACE_INFO_LIST *il=0; WLAN_AVAILABLE_NETWORK_LIST *nl=0;
    if(!open||!ifs||!nets||!con||!cls||!fre||open(2,0,&ver,&c)) return;
    if(!ifs(c,0,&il)&&il->dwNumberOfItems){ wifiIf=il->InterfaceInfo[0].InterfaceGuid;
        if(connect>=0){
            WLAN_CONNECTION_PARAMETERS cp={0}; cp.wlanConnectionMode=wlan_connection_mode_profile; cp.strProfile=wifi[connect].name; cp.dot11BssType=dot11_BSS_type_any;
            failed=con(c,&wifiIf,&cp,0)!=0;
        } else if(!nets(c,&wifiIf,0,0,&nl)){
            wifiN=0;
            for(int pass=0;pass<2;pass++) for(DWORD i=0;i<nl->dwNumberOfItems&&wifiN<4;i++){
                WLAN_AVAILABLE_NETWORK *a=&nl->Network[i]; int saved=(a->dwFlags&2)!=0, on=(a->dwFlags&1)!=0;
                if(saved!=!pass) continue;
                wchar_t nm[256]={0};
                if(saved) wcsncpy(nm,a->strProfileName,255);
                else MultiByteToWideChar(CP_UTF8,0,(char*)a->dot11Ssid.ucSSID,a->dot11Ssid.uSSIDLength,nm,255);
                int dup=!nm[0]; for(int j=0;j<wifiN;j++) if(!wcscmp(wifi[j].name,nm)) dup=1;
                if(dup) continue;
                wcscpy(wifi[wifiN].name,nm); wifi[wifiN].sig=a->wlanSignalQuality; wifi[wifiN].saved=saved; wifi[wifiN].on=on; wifiN++;
            }
            fre(nl);
        }
    }
    if(il) fre(il);
    cls(c,0);
}
static void Keys(const BYTE *k){
    INPUT in[6]={0}; int n=0; while(n<3&&k[n]) n++;
    for(int i=0;i<n;i++){ in[i].type=in[2*n-1-i].type=INPUT_KEYBOARD; in[i].ki.wVk=in[2*n-1-i].ki.wVk=k[i]; in[2*n-1-i].ki.dwFlags=KEYEVENTF_KEYUP; }
    SendInput(2*n,in,sizeof(INPUT));
}
static const BYTE KEY[8][3]={{VK_MEDIA_PREV_TRACK},{VK_MEDIA_PLAY_PAUSE},{VK_MEDIA_NEXT_TRACK},{VK_SNAPSHOT},
    {VK_LWIN,'D'},{VK_LWIN,VK_SHIFT,'S'},{VK_CONTROL,VK_SHIFT,VK_ESCAPE},{0}};
static void Btn(HDC h,const wchar_t *t,int x,int y,int w,int on){
    int hov=mx>=x&&mx<x+w&&my>=y&&my<y+34;
    Box(h,x,y,w,34,12,on?ACC:hov?Mix(LINE,ACC,.35):LINE); Text(h,t,x,y,w,34,13,1,on?RGB(18,18,18):TXT,DT_CENTER);
}
static void PaintCtl(HDC h){
    wchar_t t[320]; SYSTEM_POWER_STATUS ps={0}; GetSystemPowerStatus(&ps);
    int pc=ps.BatteryLifePercent>100?0:ps.BatteryLifePercent, ac=ps.ACLineStatus==1;
    Box(h,20,54,720,96,20,CARD);
    swprintf(t,320,L"%d%%",pc); Text(h,t,36,60,150,56,42,1,TXT,DT_LEFT);
    Text(h,ac?L_(L"⚡ Fişe takılı",L"⚡ Plugged in"):L_(L"Pilde çalışıyor",L"On battery"),200,66,520,26,16,1,ac?RGB(70,200,110):ACC,DT_LEFT);
    if(!ac&&ps.BatteryLifeTime!=(DWORD)-1){ swprintf(t,320,L_(L"Kalan süre: %lu sa %lu dk",L"Time left: %lu h %lu min"),ps.BatteryLifeTime/3600,ps.BatteryLifeTime/60%60); Text(h,t,200,92,520,22,13,0,DIM,DT_LEFT); }
    Box(h,36,128,688,10,8,LINE); if(pc) Grad(h,36,128,688*pc/100,10,pc<=20?RED:RGB(70,200,110),pc<=20?ACC:COOL);
    Box(h,20,160,720,90,20,CARD); Text(h,L_(L"Fişe göre otomatik çalışma modu",L"Switch operating mode by power source"),36,168,500,30,15,1,TXT,DT_LEFT);
    Btn(h,cf.acAuto?L_(L"Açık",L"On"):L_(L"Kapalı",L"Off"),620,168,104,cf.acAuto);
    swprintf(t,320,L_(L"Fişte: %ls",L"Plugged: %ls"),PM[cf.acp][cf.lang]); Btn(h,t,36,206,336,0);
    swprintf(t,320,L_(L"Pilde: %ls",L"Battery: %ls"),PM[cf.dcp][cf.lang]); Btn(h,t,388,206,336,0);
    Box(h,20,260,720,60,20,CARD); if(bright<0) wcscpy(t,L_(L"Parlaklık: ayarlanamıyor",L"Brightness: unavailable")); else swprintf(t,320,L_(L"Parlaklık: %d%%",L"Brightness: %d%%"),bright);
    Text(h,t,36,260,400,60,15,1,TXT,DT_LEFT); Btn(h,L"−",500,273,104,0); Btn(h,L"+",620,273,104,0);
    Box(h,20,330,720,60,20,CARD); Text(h,L_(L"Ses",L"Volume"),36,330,300,60,15,1,TXT,DT_LEFT);
    Btn(h,L"−",384,343,104,0); Btn(h,L_(L"Sessize al",L"Mute"),500,343,104,0); Btn(h,L"+",620,343,104,0);
    Box(h,20,400,720,124,20,CARD); Text(h,L_(L"Tuş gönder",L"Send keys"),36,406,300,26,14,1,DIM,DT_LEFT);
    const wchar_t *kn[]={L"⏮",L"⏯",L"⏭",L"PrtSc",L_(L"Masaüstü",L"Desktop"),L_(L"Ekran alıntısı",L"Snip"),L_(L"Görev Yöneticisi",L"Task Manager"),L_(L"Kilitle",L"Lock")};
    for(int i=0;i<8;i++) Btn(h,kn[i],36+i%4*174,436+i/4*42,166,0);
    Box(h,20,534,720,152,20,CARD); Text(h,L"Wi-Fi",36,540,300,26,14,1,DIM,DT_LEFT); Btn(h,L_(L"Yenile",L"Refresh"),620,538,104,0);
    if(!wifiN) Text(h,L_(L"Ağ listelenemedi (Wi-Fi ve Konum ayarlarını kontrol edin)",L"No networks listed (check Wi-Fi and Location settings)"),36,600,688,30,13,0,DIM,DT_CENTER);
    for(int i=0;i<wifiN;i++){ int y=574+i*27;
        Text(h,wifi[i].name,36,y,420,26,14,wifi[i].on,TXT,DT_LEFT);
        swprintf(t,320,L"%d%%   %ls",wifi[i].sig,wifi[i].on?L_(L"Bağlı",L"Connected"):wifi[i].saved?L_(L"Bağlan ›",L"Connect ›"):L_(L"Kayıtlı değil",L"Not saved"));
        Text(h,t,460,y,264,26,13,1,wifi[i].on?RGB(70,200,110):wifi[i].saved?ACC:DIM,DT_RIGHT); }
}
static void CtlClick(int x,int y){
    failed=0;
    if(y>=168&&y<202&&x>=620&&x<724) cf.acAuto=!cf.acAuto;
    else if(y>=206&&y<240&&x>=36&&x<372) cf.acp=(cf.acp+1)%4;
    else if(y>=206&&y<240&&x>=388&&x<724) cf.dcp=(cf.dcp+1)%4;
    else if(y>=273&&y<307&&x>=500&&x<724){ Bright(x<612?-10:10); return; }
    else if(y>=343&&y<377&&x>=384&&x<724){ BYTE k[3]={x<496?VK_VOLUME_DOWN:x<612?VK_VOLUME_MUTE:VK_VOLUME_UP}; Keys(k); return; }
    else if(y>=436&&y<512&&x>=36&&x<724){ int i=(y>=478)*4+(x-36)/174; if(i==7) LockWorkStation(); else Keys(KEY[i]); return; }
    else if(y>=538&&y<572&&x>=620&&x<724){ Wifi(-1); return; }
    else if(y>=574&&x>=36&&x<724){ int i=(y-574)/27; if(i<wifiN&&wifi[i].saved&&!wifi[i].on) Wifi(i); return; }
    else return;
    Cfg_(1);
}
/* ---------- Ek sekmesi ---------- */
static const wchar_t *SVC[]={L"ASUSOptimization",L"AsusAppService",L"ASUSLinkNear",L"ASUSLinkRemote",L"ASUSSoftwareManager",L"ASUSLiveUpdateAgent",
    L"ASUSSwitch",L"ASUSSystemAnalysis",L"ASUSSystemDiagnosis",L"ASUSXGMobileService",L"AsusCertService"};
static int Services(int stop){
    SC_HANDLE m=OpenSCManager(0,0,SC_MANAGER_CONNECT); int n=0; if(!m) return 0;
    for(int i=0;i<11;i++){ SC_HANDLE v=OpenService(m,SVC[i],SERVICE_QUERY_STATUS|(stop?SERVICE_STOP:0)); SERVICE_STATUS st;
        if(!v) continue;
        if(QueryServiceStatus(v,&st)&&st.dwCurrentState==SERVICE_RUNNING){ n++; if(stop&&!ControlService(v,SERVICE_CONTROL_STOP,&st)) failed=1; }
        CloseServiceHandle(v); }
    CloseServiceHandle(m); return n;
}
static int PowerCfg(const wchar_t *args){
    wchar_t sys[MAX_PATH], exe[MAX_PATH+16], cmd[512]; STARTUPINFO si={sizeof si}; PROCESS_INFORMATION pi; DWORD code=1;
    GetSystemDirectory(sys,MAX_PATH); swprintf(exe,MAX_PATH+16,L"%ls\\powercfg.exe",sys); swprintf(cmd,512,L"powercfg %ls",args);
    if(!CreateProcess(exe,cmd,0,0,FALSE,CREATE_NO_WINDOW,0,0,&si,&pi)) return 0;
    WaitForSingleObject(pi.hProcess,5000); GetExitCodeProcess(pi.hProcess,&code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); return !code;
}
static void PowerSet(const wchar_t *mode,const wchar_t *what,int v){
    wchar_t a[256]; swprintf(a,256,L"/set%lsvalueindex SCHEME_CURRENT %ls %d",mode,what,v);
    if(!PowerCfg(a)||!PowerCfg(L"/setactive SCHEME_CURRENT")) failed=1;
}
static void SetHz(int high){
    DEVMODE d={0}, m={0}; d.dmSize=m.dmSize=sizeof d; int want=60;
    if(!EnumDisplaySettings(0,ENUM_CURRENT_SETTINGS,&d)) return;
    if(high) for(int i=0;EnumDisplaySettings(0,i,&m);i++) if(m.dmPelsWidth==d.dmPelsWidth&&m.dmPelsHeight==d.dmPelsHeight&&(int)m.dmDisplayFrequency>want) want=m.dmDisplayFrequency;
    if((int)d.dmDisplayFrequency==want) return;
    d.dmDisplayFrequency=want; d.dmFields=DM_DISPLAYFREQUENCY; ChangeDisplaySettings(&d,CDS_UPDATEREGISTRY);
}
static int *BindPtr(int i){ return i<6 ? &cf.fnBind[i] : i<10 ? &cf.fnBindEx[i-6] : &cf.fnBindEx2[i-10]; }
static void SleepNow(void){
    HMODULE m=LoadLibrary(L"powrprof.dll"); if(!m) return;
    BOOLEAN (WINAPI *ss)(BOOLEAN,BOOLEAN,BOOLEAN)=(void*)GetProcAddress(m,"SetSuspendState");
    if(ss) ss(FALSE,FALSE,FALSE);
    FreeLibrary(m);
}
static int PickApp(HWND w,int idx){
    HMODULE m=LoadLibrary(L"comdlg32.dll"); if(!m) return 0;
    BOOL (WINAPI *gof)(OPENFILENAMEW*)=(void*)GetProcAddress(m,"GetOpenFileNameW");
    wchar_t fn[MAX_PATH]=L""; wcscpy(fn,appPath[idx]);
    OPENFILENAMEW o={sizeof o,w,0,L"Program (*.exe)\0*.exe\0All (*.*)\0*.*\0",0,0,0,fn,MAX_PATH,0,0,0,0,OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST};
    int ok=gof&&gof(&o);
    FreeLibrary(m);
    if(ok){ wcscpy(appPath[idx],fn); *BindPtr(idx)=33; Cfg_(1); }
    return ok;
}
static int RunAsUser(const wchar_t *file,const wchar_t *arg){
    DWORD pid=0; int ok=0; HANDLE pr,tk,dup;
    GetWindowThreadProcessId(GetShellWindow(),&pid);
    if(!pid || !(pr=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,0,pid))) return 0;
    if(OpenProcessToken(pr,TOKEN_DUPLICATE|TOKEN_QUERY,&tk)){
        if(DuplicateTokenEx(tk,MAXIMUM_ALLOWED,0,SecurityImpersonation,TokenPrimary,&dup)){
            wchar_t cl[2*MAX_PATH+16]; STARTUPINFOW si={sizeof si}; PROCESS_INFORMATION pi;
            swprintf(cl,2*MAX_PATH+16,arg?L"\"%ls\" \"%ls\"":L"\"%ls\"",file,arg);
            ok=CreateProcessWithTokenW(dup,LOGON_WITH_PROFILE,0,cl,0,0,0,&si,&pi);
            if(ok){ CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
            CloseHandle(dup);
        }
        CloseHandle(tk);
    }
    CloseHandle(pr); return ok;
}
static void Open(const wchar_t *f){ if(!RunAsUser(f,0) && !RunAsUser(L"explorer.exe",f)) failed=1; }
static void RunFnAction(HWND w,int idx,int act){
    if(act==1){ BYTE k[3]={VK_VOLUME_DOWN}; Keys(k); }
    else if(act==2){ BYTE k[3]={VK_VOLUME_UP}; Keys(k); }
    else if(act==3) MuteMic();
    else if(act==4){ int fn=Dsts(0x00100023); if(fn>=0){ DWORD v=!fn; failed=!Devs(0x00100023,(BYTE*)&v,4); } }
    else if(act==5){ cf.gv=(cf.gv+1)%9; Visual(); Cfg_(1); }
    else if(act==6) Open(L"calc.exe");
    else if(act==7){ cf.perf=(cf.perf+1)%4; chgDirty=1; Cfg_(1); Apply(); }
    else if(act==8){ cf.mode=(cf.mode+1)%7; cf.hold=1; fault=0; Cfg_(1); Apply(); }
    else if(act==9) Hz(1);
    else if(act==10){ BYTE k[3]={VK_VOLUME_MUTE}; Keys(k); }
    else if(act==11) Bright(-10);
    else if(act==12) Bright(10);
    else if(act==13){ cf.br=(cf.br+1)%4; cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==14){ cf.fx=(cf.fx+1)%13; cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==15){ BYTE k[3]={VK_LWIN,VK_SHIFT,'S'}; Keys(k); }
    else if(act==16){ BYTE k[3]={VK_MEDIA_PLAY_PAUSE}; Keys(k); }
    else if(act==17){ BYTE k[3]={VK_CONTROL,VK_SHIFT,VK_ESCAPE}; Keys(k); }
    else if(act==18) LockWorkStation();
    else if(act==19){ boostEnd=boostEnd>GetTickCount64()?0:GetTickCount64()+180000; Apply(); }
    else if(act==20){ cf.opt[O_OVL]=!cf.opt[O_OVL]; ShowWindow(ovl,cf.opt[O_OVL]?SW_SHOWNOACTIVATE:SW_HIDE); Cfg_(1); }
    else if(act==21){ if(eco>=0&&!gpuBusy) SetGpu(!eco); }
    else if(act==22){ BYTE k[3]={VK_MEDIA_NEXT_TRACK}; Keys(k); }
    else if(act==23){ BYTE k[3]={VK_MEDIA_PREV_TRACK}; Keys(k); }
    else if(act==24){ BYTE k[3]={VK_LWIN,'D'}; Keys(k); }
    else if(act==25){ cf.pulse=cf.pulse==2?0:2; cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==26){ cf.pulse=cf.pulse==1?0:1; cf.kbUse=1; InterlockedExchange(&kbDirty,1); Cfg_(1); Apply(); }
    else if(act==27){ cf.top=!cf.top; if(w) SetWindowPos(w,cf.top?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE); Cfg_(1); }
    else if(act==28) Open(L"notepad.exe");
    else if(act==29) Open(L"cmd.exe");
    else if(act==30){ cf.opt[O_NIGHT]=!cf.opt[O_NIGHT]; cf.kbUse=1; Cfg_(1); Apply(); }
    else if(act==31){ cf.opt[O_GAME]=!cf.opt[O_GAME]; Cfg_(1); Apply(); }
    else if(act==32) SleepNow();
    else if(act==33&&idx>=0&&idx<20&&appPath[idx][0]) Open(appPath[idx]);
    if(w) InvalidateRect(w,0,0);
}
static const wchar_t *ActName(int i,int v){
    if(v==33&&appPath[i][0]){ const wchar_t *s=wcsrchr(appPath[i],L'\\'); return s?s+1:appPath[i]; }
    const wchar_t *an[]={L_(L"Yok",L"None"),L_(L"Sesi Azalt",L"Vol Down"),L_(L"Sesi Artır",L"Vol Up"),
        L_(L"Mikrofon Sustur",L"Mute Mic"),L_(L"Fn-Lock",L"Fn-Lock"),L_(L"Görsel Mod",L"Visual Mode"),
        L_(L"Hesap Mak.",L"Calculator"),L_(L"Perf. Modu",L"Perf. Mode"),L_(L"Fan Modu",L"Fan Mode"),L_(L"Yenileme Hızı",L"Refresh Hz"),
        L_(L"Sesi Kapat/Aç",L"Mute Audio"),L_(L"Parlaklık −",L"Bright −"),L_(L"Parlaklık +",L"Bright +"),
        L_(L"Klavye Işık",L"KB Bright"),L_(L"Klavye Efekt",L"KB Effect"),L_(L"Ekran Alıntısı",L"Snipping"),
        L_(L"Oynat/Duraklat",L"Play/Pause"),L_(L"Görev Yön.",L"Task Mgr"),L_(L"Ekranı Kilitle",L"Lock PC"),
        L_(L"Hızlı Soğutma",L"Quick Cool"),L_(L"Gösterge",L"Overlay"),L_(L"dGPU Eco",L"dGPU Eco"),
        L_(L"Sonraki Parça",L"Next Track"),L_(L"Önceki Parça",L"Prev Track"),L_(L"Masaüstü",L"Desktop"),
        L_(L"Mikrofon Işığı",L"Mic Light"),L_(L"Müzik Işığı",L"Audio Pulse"),L_(L"Her Zaman Üstte",L"Always Top"),
        L_(L"Not Defteri",L"Notepad"),L"Terminal",L_(L"Gece Modu",L"Night Mode"),L_(L"Oyun Modu",L"Game Mode"),
        L_(L"Uyku",L"Sleep"),L_(L"Uygulama...",L"App...")};
    return an[Clamp(v,0,33)];
}
static void BindMenu(HWND w,int idx){
    int cur=*BindPtr(idx);
    HMENU m=CreatePopupMenu(), ms=CreatePopupMenu(), mp=CreatePopupMenu(), mk=CreatePopupMenu(), ma=CreatePopupMenu();
    static const int S[]={10,1,2,3,16,22,23}, P[]={7,8,19,21,9,18,32,20,27,30,31}, K[]={4,5,13,14,25,26,11,12}, A[]={6,15,17,24,28,29};
    AppendMenu(m,cur==0?MF_CHECKED:0,100,ActName(idx,0));
    for(int i=0;i<7;i++) AppendMenu(ms,cur==S[i]?MF_CHECKED:0,100+S[i],ActName(idx,S[i]));
    for(int i=0;i<11;i++) AppendMenu(mp,cur==P[i]?MF_CHECKED:0,100+P[i],ActName(idx,P[i]));
    for(int i=0;i<8;i++) AppendMenu(mk,cur==K[i]?MF_CHECKED:0,100+K[i],ActName(idx,K[i]));
    for(int i=0;i<6;i++) AppendMenu(ma,cur==A[i]?MF_CHECKED:0,100+A[i],ActName(idx,A[i]));
    AppendMenu(m,MF_POPUP,(UINT_PTR)ms,L_(L"Ses ve Medya",L"Audio & Media"));
    AppendMenu(m,MF_POPUP,(UINT_PTR)mp,L_(L"Sistem ve Güç",L"System & Power"));
    AppendMenu(m,MF_POPUP,(UINT_PTR)mk,L_(L"Klavye ve Ekran",L"Keyboard & Display"));
    AppendMenu(m,MF_POPUP,(UINT_PTR)ma,L_(L"Uygulamalar",L"Apps"));
    AppendMenu(m,MF_SEPARATOR,0,0);
    AppendMenu(m,cur==33?MF_CHECKED:0,133,L_(L"Özel Uygulama Seç (.exe)...",L"Choose Custom App (.exe)..."));
    POINT pt; GetCursorPos(&pt); SetForegroundWindow(w);
    int c=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,w,0);
    PostMessage(w,WM_NULL,0,0); DestroyMenu(m);
    if(c==133) PickApp(w,idx);
    else if(c>=100){ *BindPtr(idx)=c-100; Cfg_(1); }
}
static void PaintNew(HDC h); static void NewClick(HWND w,int x,int y);
static void PaintExt(HDC h){
    { const wchar_t *st[]={L_(L"Sistem & Güç",L"System & Power"),L_(L"Tuş Atamaları",L"Key Bindings"),L_(L"Profiller & Diğer",L"Profiles & More")};
      for(int i=0;i<3;i++){ int x=20+i*244, on=extTab==i;
          Box(h,x,50,232,30,12,on?ACC:CARD); Text(h,st[i],x,50,232,30,13,1,on?RGB(13,15,21):TXT,DT_CENTER); } }
    if(extTab==2){ PaintNew(h); return; }
    if(extTab==1){
        const wchar_t *kn[]={L"FN + F2",L"FN + F3",L"FN + F4",L"FN + C",L"FN + V",L"FN + NmEnt",L"FN + F1",L"FN + F5",L"PrtSc",L_(L"Oynat/Duraklat",L"Play/Pause"),
            L"FN + F6",L"FN + F7",L"FN + F8",L"FN + F9",L"FN + F11",L_(L"Sonraki Parça",L"Next Track"),L_(L"Önceki Parça",L"Prev Track"),L"Ctrl + Alt + 1",L"Ctrl + Alt + 2",L"Ctrl + Alt + 3"};
        Text(h,L_(L"Tuş Atamaları (20 Kısayol • Menü ve Uygulama Seçimi)",L"Key Bindings (20 Shortcuts • Menu & App Picker)"),36,88,520,40,14,1,ACC,DT_LEFT);
        for(int i=0;i<20;i++){ int col=i>=10, row=i%10, x=20+col*366, y=136+row*48, v=*BindPtr(i);
            Box(h,x,y,354,42,12,CARD);
            Text(h,kn[i],x+12,y,118,42,13,1,TXT,DT_LEFT);
            { int hov=mx>=x+132&&mx<x+310&&my>=y+5&&my<y+37;
              Box(h,x+132,y+5,178,32,10,v?ACC:hov?Mix(LINE,ACC,.35):LINE); Text(h,ActName(i,v),x+132,y+5,178,32,12,1,v?RGB(18,18,18):TXT,DT_CENTER); }
            { int hov=mx>=x+314&&mx<x+346&&my>=y+5&&my<y+37;
              Box(h,x+314,y+5,32,32,10,hov?Mix(LINE,ACC,.35):LINE); Text(h,L"▶",x+314,y+5,32,32,12,1,TXT,DT_CENTER); }
        }
        Text(h,L_(L"Eylem veya uygulama seçmek için düğmeye, denemek için ▶ simgesine tıklayın.",L"Click a button to pick an action or app, or ▶ to test it."),20,620,720,22,12,0,DIM,DT_CENTER);
        if(lastKeyDbg[0]){ wchar_t dk[64]; swprintf(dk,64,L"%ls: %ls",L_(L"Son algılanan tuş",L"Last detected key"),lastKeyDbg); Text(h,dk,20,644,720,22,12,0,ACC,DT_CENTER); }
        if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),170,14,400,36,13,0,RED,DT_CENTER);
        return;
    }
    const wchar_t *n[]={L_(L"Pencere her zaman üstte",L"Always on top"),L_(L"Otomatik Hz (fişte en yüksek, pilde 60)",L"Auto refresh rate (max on AC, 60 on battery)"),L"Fn-Lock",
        L_(L"Şarj sınırı (tıkla: +5)",L"Charge limit (click: +5)"),L_(L"Klavye: sese duyarlı ışık",L"Keyboard: audio reactive"),
        L_(L"Klavye ışığı kapanma süresi (fişte)",L"Keyboard light timeout (AC)"),L_(L"Klavye ışığı kapanma süresi (pilde)",L"Keyboard light timeout (battery)"),
        L_(L"PCIe güç tasarrufunu kapat (fişte)",L"Disable PCIe link power saving (AC)"),L_(L"Modern Standby’da ağı kapat",L"No network in Modern Standby"),
        L_(L"Kapak kapanınca çalışmaya devam (fişte)",L"Keep running with lid closed (AC)"),L_(L"Uykudan hazırda beklemeye (pilde)",L"Sleep to hibernate (battery)"),
        L_(L"iGPU için atanan bellek (UMA)",L"iGPU allocated memory (UMA)"),L"ASUS"};
    static int fn=-1, sv=0; static ULONGLONG extTm;
    ULONGLONG now=GetTickCount64();
    if(now-extTm>1500){ extTm=now; fn=Dsts(0x00100023); sv=Services(0); }
    if(umaSup==-2) umaSup=Dsts(0x00100080); wchar_t t[96];
    for(int i=0;i<13;i++){ int y=88+i*45, on=0; const wchar_t *off=L_(L"Kapalı",L"Off");
        int tri=i==7?cf.aspm:i==8?cf.net:i==9?cf.clam:0;
        if(i==0) on=cf.top; else if(i==1) on=cf.scr; else if(i==2) on=fn==1; else if(i==4) on=cf.pulse!=0; else on=tri==1;
        wcscpy(t,on?L_(L"Açık",L"On"):off);
        if(i==4) wcscpy(t,cf.pulse==2?L_(L"Mikrofon",L"Microphone"):cf.pulse==1?L_(L"Hoparlör",L"Speaker"):off);
        if(i==2&&fn<0) wcscpy(t,L_(L"Desteklenmiyor",L"Unsupported"));
        if(i>=7&&i<=9&&!tri) wcscpy(t,L_(L"Dokunulmadı",L"Untouched"));
        if(i==3) swprintf(t,96,L"%d%%",cf.chg?cf.chg:100);
        if(i==5||i==6){ int v=i==5?cf.kbAc:cf.kbDc; if(v) swprintf(t,96,L"%d %ls",v,L_(L"sn",L"s")); }
        if(i==10){ if(cf.hib) swprintf(t,96,L"%d %ls",cf.hib,L_(L"dk",L"min")); else wcscpy(t,L_(L"Dokunulmadı",L"Untouched")); }
        if(i==11){ const wchar_t *um[]={L_(L"Otomatik",L"Auto"),L"512 MB",L"1 GB",L"2 GB",L"4 GB",L"8 GB"};
            wcscpy(t,umaSup<0?L_(L"Desteklenmiyor",L"Unsupported"):um[cf.uma]); }
        if(i==12) wcscpy(t,armed?L_(L"Emin misiniz?",L"Sure?"):L_(L"Durdur",L"Stop"));
        Box(h,20,y,720,39,14,CARD);
        if(i==12){ wchar_t l[96]; swprintf(l,96,L_(L"Çalışan ASUS hizmeti: %d (Fn tuşları etkilenebilir)",L"Running ASUS services: %d (Fn keys may stop)"),sv); Text(h,l,36,y,510,39,13,1,sv?RED:TXT,DT_LEFT); }
        else Text(h,n[i],36,y,510,39,13,0,TXT,DT_LEFT);
        { int hov=mx>=560&&mx<724&&my>=y+3&&my<y+36;
          Box(h,560,y+3,164,33,11,on?ACC:hov?Mix(LINE,ACC,.35):LINE); Text(h,t,560,y+3,164,33,13,1,on?RGB(18,18,18):TXT,DT_CENTER); }
    }
    if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),170,14,400,36,13,0,RED,DT_CENTER);
}
static void ExtClick(HWND w,int x,int y){
    int was=armed; armed=failed=0;
    if(y>=50&&y<80&&x>=20&&x<740){ extTab=Clamp((x-20)/244,0,2); return; }
    if(extTab==2){ NewClick(w,x,y); return; }
    if(extTab==1){
        if(y<136||y>=616||x<20||x>=740) return;
        int col=x>=386, cx=20+col*366, row=(y-136)/48, ry=(y-136)%48, i=col*10+row;
        if(row>9||ry<5||ry>=37) return;
        if(x>=cx+132&&x<cx+310) BindMenu(w,i);
        else if(x>=cx+314&&x<cx+346) RunFnAction(w,i,*BindPtr(i));
        return;
    }
    int i=(y-88)/45;
    if(x<560||x>=724||y<88||i>12) return;
    if(i==0){ cf.top=!cf.top; SetWindowPos(w,cf.top?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE); }
    else if(i==1) cf.scr=!cf.scr;
    else if(i==2){ int fn=Dsts(0x00100023); if(fn>=0){ DWORD v=!fn; failed=!Devs(0x00100023,(BYTE*)&v,4); } return; }
    else if(i==3){ cf.chg=!cf.chg||cf.chg>=100?60:cf.chg+5; chgDirty=1; }
    else if(i==4){ cf.pulse=(cf.pulse+1)%3; cf.kbUse=1; InterlockedExchange(&kbDirty,1); }
    else if(i==5||i==6){ int *v=i==5?&cf.kbAc:&cf.kbDc; *v=*v==0?30:*v==30?60:*v==60?300:0; cf.kbUse=1; }
    else if(i==7){ cf.aspm=cf.aspm==1?2:1; PowerSet(L"ac",L"SUB_PCIEXPRESS ASPM",cf.aspm==1?0:1); }
    else if(i==8){ cf.net=cf.net==1?2:1; const wchar_t *g=L"SUB_NONE f15576e8-98b7-4186-b944-eafa664402d9";
        PowerSet(L"ac",g,cf.net!=1); PowerSet(L"dc",g,cf.net!=1); }
    else if(i==9){ cf.clam=cf.clam==1?2:1; PowerSet(L"ac",L"SUB_BUTTONS LIDACTION",cf.clam!=1); }
    else if(i==10){ cf.hib=cf.hib==0?30:cf.hib==30?60:cf.hib==60?180:30; PowerSet(L"dc",L"SUB_SLEEP HIBERNATEIDLE",cf.hib*60); }
    else if(i==11){ if(umaSup>=0){ static const DWORD UV[]={0,2,4,8,16,32}; cf.uma=(cf.uma+1)%6; DWORD v=UV[cf.uma]; failed=!Devs(0x00100080,(BYTE*)&v,4); } }
    else { if(!was){ armed=1; return; } Services(1); return; }
    Cfg_(1); Apply();
}
static int rsArm; /* sıfırlama onayı bekleniyor */
static int CanUndo(void); static int UndoX(void);
static void Paint(HDC h){
    wchar_t s[64];
    Box(h,-200,-30,990,750,0,BG);
    { static const int V[]={4,0,1,5,6,3,2,7};
      static const wchar_t *G[]={L"\xE80F",L"\xE9CA",L"\xEA80",L"\xE7F4",L"\xE7F8",L"\xE9D9",L"\xE713",L"\xE712"};
      const wchar_t *tn[]={L_(L"Giriş",L"Home"),L"Fan",L_(L"Işıklar",L"Lights"),L_(L"Ekran Ayarları",L"Screen"),L_(L"Kontrol",L"Control"),L_(L"Sistem",L"System"),L_(L"Ayarlar",L"Settings"),L_(L"Ek",L"Extra")};
      Box(h,-162,8,150,674,20,CARD);
      Logo(h,-153,17,40);
      Text(h,L"Control",-108,20,94,34,18,1,TXT,DT_LEFT);
      for(int i=0;i<8;i++){ int y=70+i*48, on=page==V[i], hov=mx<0&&my>=y&&my<y+42;
        if(on){ Box(h,-154,y+1,134,40,14,Mix(CARD,ACC,.17)); Box(h,-154,y+11,4,20,4,ACC); Box(h,20,22,5,22,5,ACC); Text(h,tn[i],34,14,300,36,24,1,TXT,DT_LEFT); }
        else if(hov) Box(h,-154,y+1,134,40,14,LINE);
        Icon(h,G[i],-148,y,30,42,hov?21:19,on||hov?ACC:DIM); Text(h,tn[i],-112,y,94,42,13,on,on||hov?TXT:DIM,DT_LEFT); } }
    Text(h,linkOk?L_(L"● Bağlı",L"● Connected"):L_(L"● Bağlantı yok",L"● No connection"),-150,648,130,28,13,0,linkOk?RGB(70,210,130):RED,DT_LEFT);
    if(page!=2&&page!=4&&page!=5){ Box(h,630,18,110,28,12,rsArm?RED:CARD);
        Text(h,rsArm?L_(L"Emin misiniz?",L"Are you sure?"):L_(L"Varsayılan",L"Defaults"),630,18,110,28,13,1,TXT,DT_CENTER); }
    if(page!=2&&CanUndo()){ int ux=UndoX(); Box(h,ux,18,110,28,12,CARD); Text(h,L_(L"Geri al",L"Undo"),ux,18,110,28,13,1,TXT,DT_CENTER); }
    if(page==3) PaintSys(h);
    else if(page==2) PaintSet(h);
    else if(page==7) PaintExt(h);
    else if(page==4) PaintHome(h);
    else if(page==5) PaintVis(h);
    else if(page==6) PaintCtl(h);
    else if(page) PaintKb(h);
    else {
    Gauge(h,0); Gauge(h,1);
    const wchar_t *mn[]={L_(L"Otomatik",L"Auto"),L_(L"Kapalı",L"Off"),L_(L"Eğri",L"Curve"),L_(L"Manuel",L"Manual"),L_(L"Akıllı",L"Smart"),L_(L"Hedef °C",L"Target °C"),L_(L"Maksimum",L"Max")};
    const wchar_t *pn[]={L"0-RPM",L_(L"Sessiz",L"Silent"),L_(L"Dengeli",L"Balanced"),L"Turbo"};
    Box(h,20,226,720,44,18,CARD);
    for(int i=0;i<7;i++){
        if(cf.mode==i) Box(h,24+i*102,230,100,36,14,ACC);
        Text(h,mn[i],24+i*102,230,100,36,14,1,cf.mode==i?RGB(13,15,21):TXT,DT_CENTER);
    }
    Box(h,20,282,720,212,20,CARD);
    if(cf.mode==M_MANUAL) for(int f=0;f<2;f++){
        int y=345+f*80, v=cf.man[f];
        Text(h,f?L"GPU":L"CPU",40,y-14,60,28,15,1,DIM,DT_LEFT);
        Box(h,100,y-4,540,8,8,LINE); Box(h,100,y-4,v*540/100,8,8,ACC); Box(h,89+v*540/100,y-11,22,22,22,ACC);
        swprintf(s,64,L"%d%%",v); Text(h,s,655,y-14,70,28,18,1,TXT,DT_RIGHT);
        if(f) Text(h,L_(L"Sıcaklıktan bağımsız sabit hız (BIOS koruması hariç)",L"Constant speed regardless of temperature (except BIOS protection)"),20,455,720,24,14,0,DIM,DT_CENTER);
    } else if(cf.mode==M_TARGET){
        int v=(cf.target-55)*540/30;
        swprintf(s,64,L"%d°C",cf.target); Text(h,s,20,300,720,60,44,1,ACC,DT_CENTER);
        Box(h,100,385,540,8,8,LINE); Box(h,100,385,v,8,8,ACC); Box(h,89+v,378,22,22,22,ACC);
        Text(h,L_(L"Fanlar bu sıcaklığı korumak için hızını kendisi ayarlar",L"Fans adjust themselves to hold this temperature"),20,430,720,24,14,0,DIM,DT_CENTER);
    } else if(cf.mode==M_SMART || cf.mode==M_MAX){
        Text(h,cf.mode==M_MAX?L"100%":preset>0?pn[preset]:L"…",20,330,720,60,44,1,ACC,DT_CENTER);
        Text(h,cf.mode==M_MAX?L_(L"Her iki fan tam hızda",L"Both fans at full speed"):L_(L"<60° Sessiz  •  60–74° Dengeli  •  75°+ Turbo",L"<60° Silent  •  60–74° Balanced  •  75°+ Turbo"),20,420,720,24,14,0,DIM,DT_CENTER);
    } else {
        Box(h,400,18,220,28,12,cf.solo?ACC:CARD);
        Text(h,cf.solo?L_(L"Diğer noktaları koru: AÇIK",L"Keep other points: ON"):L_(L"Diğer noktaları koru: KAPALI",L"Keep other points: OFF"),400,18,220,28,13,1,cf.solo?RGB(13,15,21):TXT,DT_CENTER);
        for(int i=0;i<2;i++){ Box(h,36+i*66,292,62,24,10,tab==i?LINE:CARD);
            Text(h,i?L"GPU":L"CPU",36+i*66,292,62,24,13,1,tab==i?TXT:DIM,DT_CENTER); }
        const wchar_t *pf[]={L_(L"Oyun",L"Game"),L_(L"Ders",L"Study"),L_(L"Film",L"Movie"),L_(L"Kaydet",L"Save")};
        for(int i=0;i<4;i++){ Box(h,176+i*52,292,50,24,10,i==3&&saving?ACC:BG); Text(h,pf[i],176+i*52,292,50,24,12,1,i==3&&saving?RGB(13,15,21):TXT,DT_CENTER); }
        for(int i=0;i<4;i++){ Box(h,388+i*87,292,82,24,10,LINE); Text(h,pn[i],388+i*87,292,82,24,13,1,TXT,DT_CENTER); }
        for(int p=0;p<=100;p+=50) Box(h,70,PY(p),648,1,0,LINE);
        for(int t=30;t<=100;t+=10){ swprintf(s,64,L"%d°",t); Text(h,s,PX(t)-25,472,50,18,12,0,DIM,DT_CENTER); }
        if(temp[tab]>=30&&temp[tab]<=100) Box(h,PX(temp[tab]),PY(100),1,PY(0)-PY(100),0,RGB(30,200,140));
        HGDIOBJ o=Pen(h,4,cf.mode==M_CURVE?ACC:DIM);
        MoveToEx(h,PX(30),PY(cf.curve[tab][0]),0);
        for(int i=0;i<NP;i++) LineTo(h,PX(cf.ct[tab][i]),PY(cf.curve[tab][i]));
        LineTo(h,PX(100),PY(cf.curve[tab][NP-1]));
        Unpen(h,o);
        for(int i=0;i<NP;i++){
            int v=cf.curve[tab][i], x=PX(cf.ct[tab][i]); Box(h,x-7,PY(v)-7,14,14,14,TXT);
            swprintf(s,64,L"%d%%",v); Text(h,s,x-25,PY(v)-27,50,18,12,1,TXT,DT_CENTER);
        }
    }
    const wchar_t *lb[]={L_(L"Fanların durma sıcaklığı",L"Fans stop at (≤)"),L_(L"Fanların başlama sıcaklığı",L"Fans restart at (≥)"),
        L_(L"Koruma sıcaklığı (BIOS)",L"BIOS takes over at (≥)"),L_(L"Programa dönüş sıcaklığı",L"Return to program (≤)")};
    int val[]={cf.stop,cf.start,cf.cut,cf.back};
    for(int i=0;i<4;i++){
        int x=20+(i%2)*366, y=506+(i/2)*52;
        Box(h,x,y,354,44,16,CARD); Text(h,lb[i],x+14,y,210,44,13,0,DIM,DT_LEFT);
        Box(h,x+232,y+8,28,28,10,LINE); Text(h,L"−",x+232,y+6,28,28,18,1,TXT,DT_CENTER);
        swprintf(s,64,L"%d°C",val[i]); Text(h,s,x+262,y,48,44,15,1,TXT,DT_CENTER);
        Box(h,x+314,y+8,28,28,10,LINE); Text(h,L"+",x+314,y+6,28,28,18,1,TXT,DT_CENTER);
    }
    const wchar_t *info = fault?L_(L"Fan dönmüyor! Kontrol BIOS’ta",L"Fan stalled! BIOS in control")
        : cf.hold&&(cf.opt[O_POWER]||cf.opt[O_NIGHT]||cf.opt[O_GAME])?L_(L"Elle seçim: otomasyon duraklatıldı (Sistem’den yeniden açın)",L"Manual choice: automation paused (toggle it in System)")
        : !linkOk?L_(L"EC okunamıyor: ASUS System Control Interface kurulu mu?",L"Cannot read EC: is ASUS System Control Interface installed?")
        : cf.mode==M_AUTO&&preset<0?L_(L"Fanları BIOS yönetiyor",L"BIOS is managing the fans")
        : hot?L_(L"Sıcaklık koruması: kontrol BIOS’ta",L"Thermal protection: BIOS in control")
        : (idle&&cf.mode!=M_MANUAL)||cf.mode==M_OFF?L_(L"Fanlar durduruldu",L"Fans stopped")
        : L_(L"Fanlar FX Control tarafından yönetiliyor",L"The program is managing the fans");
    const wchar_t *rn[]={L_(L"Yumuşak",L"Smooth"),L_(L"Hızlı",L"Fast"),L_(L"Anında",L"Instant")};
    Box(h,20,610,354,40,16,cf.safe?ACC:CARD);
    Text(h,cf.safe?L_(L"Sıcaklık koruması: AÇIK",L"Safety cut-in: ON"):L_(L"Koruma: KAPALI (sınır 92°C)",L"Safety: OFF (limit 92°C)"),20,610,354,40,14,1,cf.safe?RGB(13,15,21):TXT,DT_CENTER);
    Box(h,386,610,354,40,16,CARD); swprintf(s,64,L"%ls: %ls",L_(L"Hız geçişi",L"Ramp"),rn[cf.ramp]); Text(h,s,386,610,354,40,14,1,TXT,DT_CENTER);
    Text(h,info,20,658,720,24,13,0,hot||!linkOk?ACC:DIM,DT_CENTER);
    }
}
static void Drag(int x,int y){
    if(page) Color()[drag]=Clamp((x-100)*255/540,0,255);
    else if(cf.mode==M_MANUAL) cf.man[drag]=Clamp((x-100)*100/540,0,100);
    else if(cf.mode==M_TARGET) cf.target=Clamp(55+(x-100)*30/540,55,85);
    else {
        int *c=cf.curve[tab], *t=cf.ct[tab], v=Clamp((466-y)*100/125,0,100);
        c[drag]=v;
        t[drag]=Clamp(30+(x-70)*70/648, drag?t[drag-1]+2:30, drag<NP-1?t[drag+1]-2:100);
        if(!cf.solo) for(int i=0;i<NP;i++) if((i<drag&&c[i]>v)||(i>drag&&c[i]<v)) c[i]=v;
    }
}
static int KbClick(int x,int y){
    int in=x>=36&&x<724;
    if(y>=167&&y<193){
        if(cf.cam){
            if(x>=320&&x<458){ cf.camLR=(cf.camLR+1)%8; Cfg_(1); return 0; }
            if(x>=464&&x<602){ cf.camUD=(cf.camUD+1)%8; Cfg_(1); return 0; }
            if(x>=608&&x<724){ cf.cam=0; CamToggle(mainW,0); Cfg_(1); return 0; }
        } else if(x>=504&&x<724){ cf.cam=1; CamToggle(mainW,1); Cfg_(1); return 0; }
    }
    if(y>=240){ if(y<292){ if(in&&y>=246&&y<282){ cf.fx=5+Clamp((x-36)*8/688,0,7); cf.pulse=cf.fx==10?(cf.pulse?cf.pulse:1):0; return 1; } return 0; } y-=44; }
    if(y>=69&&y<95&&x>=360&&x<724){ int i=(x-360)/124;
        if(i==0) cf.kbAwake=!cf.kbAwake; else if(i==1) cf.kbSleep=!cf.kbSleep; else cf.kbBoot=!cf.kbBoot; return 1; }
    if(in&&y>=102&&y<138) cf.br=Clamp((x-36)*4/688,0,3);
    else if(in&&y>=200&&y<236){ cf.fx=Clamp((x-36)*5/688,0,4); cf.pulse=0; }
    else if(y>=298&&y<346&&x>=36&&x<564&&(x-36)%66<48){ COLORREF c=SW[(x-36)/66];
        int *cc=Color(); cc[0]=GetRValue(c); cc[1]=GetGValue(c); cc[2]=GetBValue(c); }
    else if(cf.fx==4&&in&&y>=265&&y<293){ zone=Clamp((x-36)/232,0,2); return 0; }
    else if(cf.fx==4&&y>=548&&y<588){ int k=x>=388, r=x-36-k*352, d=r>=0&&r<40?-1:r>=296&&r<336?1:0;
        if(k) cf.th+=d; else cf.tw+=d; Fix(); return d!=0; }
    else if(cf.fx==11&&y>=517&&y<544&&x>=464&&x<724){ cf.scrDim=!cf.scrDim; return 1; }
    else if((cf.fx==10||cf.pulse)&&y>=517&&y<543&&x>=484&&x<724){ cf.pulse=x>=604?2:1; return 1; }
    else if((cf.fx==10||cf.pulse)&&in&&y>=550&&y<586){ cf.audioMode=Clamp((x-36)*6/688,0,5); return 1; }
    else if(in&&y>=550&&y<586) cf.spd=Clamp((x-36)*3/688,0,2);
    else { if(x>=85&&x<=655&&y>=362&&y<486) drag=(y-362)/42; return 0; }
    return 1;
}
static void Changed(void){
    if(page==1){ cf.kbUse=1; InterlockedExchange(&kbDirty,1); }
    Cfg_(1); Apply();
}
static Cfg undoC; static wchar_t undoApp[20][MAX_PATH]; static AP undoAp[NA]; static int hasUndo, undoPage, undoTab;
/* Varsayılan'ın yanında; o yoksa sağ köşede; Fan'da "noktaları koru" varsa onun solunda */
static int UndoX(void){
    if(page==0&&(cf.mode==M_AUTO||cf.mode==M_OFF||cf.mode==M_CURVE)) return 280;
    return page==4||page==5?630:510;
}
static int CanUndo(void){ return hasUndo && page==undoPage && (page!=7||extTab==undoTab) && (memcmp(&undoC,&cf,sizeof cf)||memcmp(undoApp,appPath,sizeof appPath)||memcmp(undoAp,ap,sizeof ap)); }
static void ApplyAll(HWND w){
    Fix(); InterlockedExchange(&kbDirty,cf.kbUse); chgDirty=1; Visual(); CamToggle(w,cf.cam);
    SetWindowPos(w,cf.top?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
    ShowWindow(ovl,cf.opt[O_OVL]?SW_SHOWNOACTIVATE:SW_HIDE); Cfg_(1); Apply();
}
static void AppOff(void){ if(apOn>=0){ Put(&cf,&apBase); apOn=-1; InterlockedExchange(&kbDirty,cf.kbUse); chgDirty=1; Apply(); } }
static void AppTick(void){
    static ULONGLONG last; if(GetTickCount64()-last<2000) return; last=GetTickCount64();
    int found=-1, any=0; for(int i=0;i<NA;i++) any|=ap[i].path[0]!=0;
    HANDLE sn=any?CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0):INVALID_HANDLE_VALUE;
    if(sn!=INVALID_HANDLE_VALUE){
        PROCESSENTRY32W pe={sizeof pe};
        if(Process32FirstW(sn,&pe)) do for(int i=0;i<NA;i++){
            const wchar_t *b=wcsrchr(ap[i].path,L'\\');
            if(b && !_wcsicmp(b+1,pe.szExeFile) && (found<0||i<found)) found=i;
        } while(Process32NextW(sn,&pe));
        CloseHandle(sn);
    }
    if(found==apOn) return;
    AppOff();
    if(found>=0){ Snap(&apBase,&cf); Put(&cf,&ap[found]); cf.hold=1; apOn=found; Fix(); InterlockedExchange(&kbDirty,cf.kbUse); chgDirty=1; Apply(); }
    hasUndo=0;
}
static int FileDlg(HWND w,int save,wchar_t *fn,const wchar_t *filter,const wchar_t *ext){
    HMODULE m=LoadLibrary(L"comdlg32.dll"); if(!m) return 0;
    BOOL (WINAPI *f)(OPENFILENAMEW*)=(void*)GetProcAddress(m,save?"GetSaveFileNameW":"GetOpenFileNameW");
    OPENFILENAMEW o={sizeof o}; o.hwndOwner=w; o.lpstrFilter=filter; o.lpstrFile=fn; o.nMaxFile=MAX_PATH; o.lpstrDefExt=ext;
    o.Flags=save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;
    int ok=f&&f(&o); FreeLibrary(m); return ok;
}
typedef struct { DWORD magic; Cfg c; wchar_t app[20][MAX_PATH]; AP ap[NA]; } Backup;
static void Transfer(HWND w,int save){
    wchar_t fn[MAX_PATH]=L""; static Backup b;
    if(!FileDlg(w,save,fn,L"FX Control (*.fxc)\0*.fxc\0",L"fxc")) return;
    HANDLE f=CreateFileW(fn,save?GENERIC_WRITE:GENERIC_READ,FILE_SHARE_READ,0,save?CREATE_ALWAYS:OPEN_EXISTING,0,0);
    DWORD n=0; if(f==INVALID_HANDLE_VALUE){ failed=1; return; }
    if(save){
        b.magic=0x31435846; b.c=cf; if(apOn>=0) Put(&b.c,&apBase);
        memcpy(b.app,appPath,sizeof appPath); memcpy(b.ap,ap,sizeof ap);
        if(!WriteFile(f,&b,sizeof b,&n,0)||n!=sizeof b) failed=1;
    } else if(ReadFile(f,&b,sizeof b,&n,0) && n==sizeof b && b.magic==0x31435846 && b.c.ver==def.ver){
        AppOff(); b.c.autorun=cf.autorun; cf=b.c;
        memcpy(appPath,b.app,sizeof appPath); memcpy(ap,b.ap,sizeof ap);
        for(int i=0;i<20;i++) appPath[i][MAX_PATH-1]=0;
        for(int i=0;i<NA;i++) ap[i].path[MAX_PATH-1]=0;
        ApplyAll(w);
    } else failed=1;
    CloseHandle(f);
}
static void PaintNew(HDC h){
    Box(h,20,90,720,264,20,CARD); Text(h,L_(L"Uygulama profilleri",L"App profiles"),36,98,400,26,14,1,ACC,DT_LEFT);
    for(int i=0;i<NA;i++){ int y=130+i*46, used=ap[i].path[0]!=0; const wchar_t *b=wcsrchr(ap[i].path,L'\\');
        Box(h,36,y,360,34,12,apOn==i?ACC:LINE);
        Text(h,used&&b?b+1:L_(L"+ Program seç",L"+ Choose program"),48,y,336,34,13,1,apOn==i?RGB(13,15,21):TXT,DT_CENTER);
        if(used){ Box(h,408,y,204,34,12,LINE); Text(h,L_(L"Güncel ayarı al",L"Capture current"),408,y,204,34,13,1,TXT,DT_CENTER);
            Box(h,624,y,100,34,12,LINE); Text(h,L_(L"Sil",L"Remove"),624,y,100,34,13,1,TXT,DT_CENTER); } }
    Text(h,L_(L"Fan, eğri, performans modu ve klavye efekti kaydedilir",L"Saves fan, curve, performance mode and keyboard effect"),36,318,688,26,12,0,DIM,DT_CENTER);
    const wchar_t *lb[]={L_(L"Fan yavaşlama gecikmesi",L"Fan slow-down delay"),L_(L"Sıcaklık uyarısı",L"Temperature alert"),L_(L"Tepsi simgesinde sıcaklık",L"Temperature in tray icon")};
    Box(h,20,368,720,164,20,CARD);
    for(int i=0;i<3;i++){ int y=382+i*48; wchar_t v[16];
        if(i==0) swprintf(v,16,L"%d°C",cf.hyst);
        else if(i==1 && cf.alert) swprintf(v,16,L"%d°C",cf.alert);
        else wcscpy(v,i==2&&cf.trayTemp?L_(L"Açık",L"On"):L_(L"Kapalı",L"Off"));
        Text(h,lb[i],36,y,400,34,15,0,TXT,DT_LEFT); Box(h,604,y,120,34,12,LINE); Text(h,v,604,y,120,34,13,1,TXT,DT_CENTER); }
    for(int i=0;i<2;i++){ int x=20+i*366; Box(h,x,548,354,40,14,CARD);
        Text(h,i?L_(L"Ayarları içe aktar",L"Import settings"):L_(L"Ayarları dışa aktar",L"Export settings"),x,548,354,40,14,1,TXT,DT_CENTER); }
    if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),20,600,720,24,14,0,ACC,DT_CENTER);
}
static void NewClick(HWND w,int x,int y){
    for(int i=0;i<NA;i++){ int t=130+i*46; if(y<t||y>=t+34) continue;
        if(x>=36&&x<396){ wchar_t fn[MAX_PATH]=L""; if(!FileDlg(w,0,fn,L"Program (*.exe)\0*.exe\0",L"exe")) return;
            AppOff(); wcscpy(ap[i].path,fn); Snap(&ap[i],&cf); }
        else if(ap[i].path[0]&&x>=408&&x<612){ Snap(&ap[i],&cf); if(apOn==i) apOn=-1; }
        else if(ap[i].path[0]&&x>=624&&x<724){ AppOff(); memset(&ap[i],0,sizeof ap[i]); }
        else return;
        Cfg_(1); return; }
    if(x>=604&&x<724&&y>=382&&y<416) cf.hyst=(cf.hyst+1)%11;
    else if(x>=604&&x<724&&y>=430&&y<464) cf.alert=!cf.alert?75:cf.alert>=95?0:cf.alert+5;
    else if(x>=604&&x<724&&y>=478&&y<512) cf.trayTemp=!cf.trayTemp;
    else { if(y>=548&&y<588&&x>=20&&x<740) Transfer(w,x<386); return; }
    Cfg_(1); Apply();
}
static void PageReset(HWND w){
    #define DEF_(f) cf.f=def.f
    #define DEFA(f) memcpy(cf.f,def.f,sizeof cf.f)
    failed=0;
    if(page==0){ DEF_(mode); DEFA(man); DEFA(curve); DEFA(ct); DEFA(prof); DEF_(stop); DEF_(start); DEF_(cut); DEF_(back);
        DEF_(ramp); DEF_(safe); DEF_(target); DEF_(solo); DEF_(hold); tab=saving=fault=0; boostEnd=0; }
    else if(page==1){ DEF_(br); DEF_(fx); DEFA(rgb); DEF_(spd); DEFA(tc); DEF_(tw); DEF_(th); DEF_(pulse); DEF_(audioMode); DEF_(scrDim);
        DEF_(kbAwake); DEF_(kbSleep); DEF_(kbBoot); DEF_(camLR); DEF_(camUD); DEF_(cam); CamToggle(w,cf.cam); zone=0; }
    else if(page==3){ DEFA(opt); DEF_(ns); DEF_(ne); DEF_(perf); DEF_(hold); boostEnd=0; chgDirty=1; ShowWindow(ovl,SW_HIDE); }
    else if(page==6){ DEF_(acAuto); DEF_(acp); DEF_(dcp); }
    else if(page==7&&extTab==1){ DEFA(fnBind); DEFA(fnBindEx); DEFA(fnBindEx2); memset(appPath,0,sizeof appPath); }
    else if(page==7&&extTab==2){ DEF_(hyst); DEF_(alert); DEF_(trayTemp); AppOff(); memset(ap,0,sizeof ap); }
    else if(page==7){
        /* yalnızca daha önce değiştirilen Windows güç ayarları geri alınır */
        if(cf.aspm) PowerSet(L"ac",L"SUB_PCIEXPRESS ASPM",1);
        if(cf.net){ const wchar_t *g=L"SUB_NONE f15576e8-98b7-4186-b944-eafa664402d9"; PowerSet(L"ac",g,1); PowerSet(L"dc",g,1); }
        if(cf.clam) PowerSet(L"ac",L"SUB_BUTTONS LIDACTION",1);
        if(cf.hib) PowerSet(L"dc",L"SUB_SLEEP HIBERNATEIDLE",180*60);
        if(cf.uma&&umaSup>=0){ DWORD v=0; if(!Devs(0x00100080,(BYTE*)&v,4)) failed=1; }
        cf.aspm=cf.net=cf.clam=cf.hib=cf.uma=0;
        cf.chg=100; chgDirty=1; DEF_(pulse); InterlockedExchange(&kbDirty,1);
        DEF_(top); DEF_(scr); DEF_(kbAc); DEF_(kbDc); SetWindowPos(w,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE); }
    #undef DEF_
    #undef DEFA
    Changed();
}
static void Click0(HWND w,int x,int y);
static void Click(HWND w,int x,int y){
    if(page!=2&&x>=UndoX()&&x<UndoX()+110&&y>=18&&y<46&&CanUndo()){
        rsArm=0; cf=undoC; memcpy(appPath,undoApp,sizeof appPath); memcpy(ap,undoAp,sizeof ap); hasUndo=0; ApplyAll(w); return; }
    static Cfg b; static wchar_t ba[20][MAX_PATH]; static AP bp[NA];
    b=cf; memcpy(ba,appPath,sizeof ba); memcpy(bp,ap,sizeof bp);
    int pg=page, et=extTab;
    Click0(w,x,y);
    if(pg==2){ hasUndo=0; return; }
    if(drag>=0||memcmp(&b,&cf,sizeof cf)||memcmp(ba,appPath,sizeof ba)||memcmp(bp,ap,sizeof bp)){
        undoC=b; memcpy(undoApp,ba,sizeof ba); memcpy(undoAp,bp,sizeof bp); hasUndo=1; undoPage=pg; undoTab=et; }
}
static void Click0(HWND w,int x,int y){
    { int was=rsArm; rsArm=0;
      if(page!=2&&page!=4&&page!=5&&x>=630&&x<740&&y>=18&&y<46){ armed=0; if(was) PageReset(w); else rsArm=1; return; } }
    if(x<0){ static const int V[]={4,0,1,5,6,3,2,7}; if(y>=70&&y<454){ page=V[(y-70)/48]; armed=saving=failed=0; if(page==6){ Bright(0); if(!wifiN) Wifi(-1); } } return; }
    if(page==6){ CtlClick(x,y); return; }
    if(page==7){ ExtClick(w,x,y); return; }
    if(page==3){ SysClick(w,x,y); return; }
    if(page==2){ SetClick(w,x,y); Visual(); return; }
    if(page==4&&eco>=0&&y>=592&&y<636&&x>=200&&x<734){ int off=x>=470, was=armed; armed=failed=0;
        if(gpuBusy||off==eco) return;
        if(off&&!was){ armed=1; return; }
        SetGpu(off); return; }
    if(page==4){ armed=0;
        if(eco<0&&y>=506&&y<642&&x>=20&&x<740){ cf.perf=Clamp((x-20)/182,0,3); chgDirty=1; Cfg_(1); Apply(); }
        else if(eco>=0&&y>=494&&y<575&&x>=20&&x<740){ cf.perf=(x-20)/180; chgDirty=1; Cfg_(1); Apply(); }
        return; }
    if(page==5){ if(x>=20&&x<740&&y>=64&&y<673){ cf.gv=(y-64)/207*3+(x-20)/244; Visual(); Cfg_(1); } return; }
    if(page){ if(KbClick(x,y)) Changed(); else if(drag>=0){ SetCapture(w); Drag(x,y); } return; }
    if(y>=18&&y<46&&x>=400&&x<620&&(cf.mode==M_AUTO||cf.mode==M_OFF||cf.mode==M_CURVE)) cf.solo=!cf.solo;
    else if(y>=226&&y<270&&x>=24&&x<738) { cf.mode=Clamp((x-24)/102,0,6); cf.hold=1; fault=0; }
    else if(y>=610&&y<650&&x>=20&&x<374) cf.safe=!cf.safe;
    else if(y>=610&&y<650&&x>=386&&x<740) cf.ramp=(cf.ramp+1)%3;
    else if(y>=506&&y<602){
        int col=x>=386, i=(y>=558)*2+col, r=x-20-col*366, d=r>=226&&r<266?-1:r>=308&&r<348?1:0;
        int *v[]={&cf.stop,&cf.start,&cf.cut,&cf.back};
        *v[i]+=d; Fix();
    }
    else if(y<282||y>=494||cf.mode==M_SMART||cf.mode==M_MAX) return;
    else if(cf.mode==M_MANUAL){ if(x>=85&&x<=655) drag=y>=385; }
    else if(cf.mode==M_TARGET){ if(x>=85&&x<=655&&y>=365&&y<415) drag=0; }
    else if(y<320&&x>=36&&x<164){ tab=x>=102; return; }
    else if(y<320&&x>=176&&x<384){ int p=(x-176)/52;
        if(p==3){ saving=!saving; return; }
        for(int f=0;f<2;f++){
            memcpy(saving?cf.prof[p][f][0]:cf.ct[f], saving?cf.ct[f]:cf.prof[p][f][0], sizeof cf.ct[f]);
            memcpy(saving?cf.prof[p][f][1]:cf.curve[f], saving?cf.curve[f]:cf.prof[p][f][1], sizeof cf.curve[f]); }
        if(!saving){ cf.mode=M_CURVE; Fix(); }
        saving=0; }
    else if(y<320&&x>=388&&x<736){ int p=(x-388)/87;
        for(int f=0;f<2;f++){ memcpy(cf.ct[f],PT,sizeof PT); memcpy(cf.curve[f],PRE[p],sizeof PRE[p]); }
        cf.mode=M_CURVE; }
    else for(int i=0;i<NP;i++) if(abs(x-PX(cf.ct[tab][i]))<14 && abs(y-PY(cf.curve[tab][i]))<22) drag=i;
    if(drag>=0){ SetCapture(w); Drag(x,y); }
    else Changed();
}
static NOTIFYICONDATA ni; static HICON appIcon;
static void TrayTemp(void){
    static HICON base, cur; static int shown=-1;
    if(!base) base=ni.hIcon;
    int t=cf.trayTemp?(temp[0]>temp[1]?temp[0]:temp[1]):-1;
    if(t==shown) return;
    shown=t; HICON old=cur; cur=0;
    if(t>=0){
        HDC sd=GetDC(0), dc=CreateCompatibleDC(sd); HBITMAP col=CreateCompatibleBitmap(sd,32,32), msk=CreateBitmap(32,32,1,1,0);
        HFONT fo=CreateFontW(-26,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Segoe UI");
        HGDIOBJ ob=SelectObject(dc,msk); PatBlt(dc,0,0,32,32,BLACKNESS);
        SelectObject(dc,col); PatBlt(dc,0,0,32,32,BLACKNESS);
        HGDIOBJ of=SelectObject(dc,fo); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,t>=80?RGB(255,90,90):RGB(255,255,255));
        wchar_t s[8]; swprintf(s,8,L"%d",t); RECT r={0,0,32,32}; DrawTextW(dc,s,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        SelectObject(dc,of); SelectObject(dc,ob);
        ICONINFO ii={TRUE,0,0,msk,col}; cur=CreateIconIndirect(&ii);
        DeleteObject(fo); DeleteObject(col); DeleteObject(msk); DeleteDC(dc); ReleaseDC(0,sd);
    }
    ni.hIcon=cur?cur:base; if(old) DestroyIcon(old);
}
static void TrayMenu(HWND w){
    const wchar_t *mn[]={L_(L"Otomatik",L"Auto"),L_(L"Kapalı",L"Off"),L_(L"Eğri",L"Curve"),L_(L"Manuel",L"Manual"),L_(L"Akıllı",L"Smart"),L_(L"Hedef °C",L"Target °C"),L_(L"Maksimum",L"Max")};
    HMENU m=CreatePopupMenu(), fan=CreatePopupMenu(), op=CreatePopupMenu();
    for(int i=0;i<7;i++) AppendMenu(fan,cf.mode==i?MF_CHECKED:0,100+i,mn[i]);
    for(int i=0;i<4;i++) AppendMenu(op,cf.perf==i?MF_CHECKED:0,200+i,PM[i][cf.lang]);
    AppendMenu(m,0,1,L_(L"FX Control’ü aç",L"Open FX Control"));
    AppendMenu(m,MF_POPUP,(UINT_PTR)fan,L_(L"Fan modu",L"Fan mode"));
    AppendMenu(m,MF_POPUP,(UINT_PTR)op,L_(L"Çalışma modu",L"Operating mode"));
    AppendMenu(m,MF_SEPARATOR,0,0); AppendMenu(m,0,2,L_(L"Kapat",L"Exit"));
    POINT pt; GetCursorPos(&pt); SetForegroundWindow(w);
    int c=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,w,0);
    PostMessage(w,WM_NULL,0,0); DestroyMenu(m);
    if(c==1) PostMessage(w,WM_APP+1,0,WM_LBUTTONUP);
    else if(c==2) DestroyWindow(w);
    else if(c>=100){ if(c<200){ cf.mode=c-100; cf.hold=1; fault=0; } else { cf.perf=c-200; chgDirty=1; }
        Cfg_(1); Apply(); InvalidateRect(w,0,0); }
}
#define DW 440
#define DH 254
static void CloseDone(HWND d,int act){
    HWND w=GetWindow(d,GW_OWNER);
    if(act<2&&closeChk){ cf.closeAct=act+1; Cfg_(1); }
    DestroyWindow(d);
    if(act==0) ShowWindow(w,SW_HIDE); else if(act==1) DestroyWindow(w); else { ShowWindow(w,SW_SHOW); SetForegroundWindow(w); }
}
static void ClosePaint(HDC h){
    const wchar_t *bn[]={L_(L"Arka Planda Tut",L"Minimize to Tray"),L_(L"Uygulamayı Kapat",L"Exit App"),L_(L"İptal",L"Cancel")};
    Box(h,-2,-2,DW+4,DH+4,0,CARD);
    Logo(h,(DW-56)/2,28,56);
    Text(h,L_(L"Arka planda çalışsın mı?",L"Keep running in background?"),24,98,DW-48,28,19,1,TXT,DT_CENTER);
    Icon(h,L"\xE8BB",DW-40,8,32,28,10,mx>=DW-40&&my<36?RED:DIM);
    Box(h,24,194,392,36,12,closeChk?Mix(CARD,ACC,.17):Mix(CARD,LINE,.6));
    Box(h,176,203,18,18,6,closeChk?ACC:Mix(LINE,DIM,.35));
    if(closeChk) Text(h,L"✓",176,202,18,18,12,1,RGB(13,15,21),DT_CENTER);
    Text(h,L_(L"Seçimi koru",L"Remember"),202,198,120,28,13,0,closeChk?TXT:DIM,DT_LEFT);
    for(int i=0;i<3;i++){ int x=24+i*134, hov=mx>=x&&mx<x+124&&my>=144&&my<184;
        if(closeSel==i) Box(h,x-2,142,128,44,14,i==1?RED:TXT);
        Box(h,x,144,124,40,12,i==0?ACC:i==1?Mix(CARD,RED,hov?.55:.28):hov?Mix(LINE,ACC,.3):LINE);
        Text(h,bn[i],x,144,124,40,13,1,i==0?RGB(13,15,21):TXT,DT_CENTER); }
}
static LRESULT CALLBACK CloseProc(HWND d,UINT m,WPARAM wp,LPARAM lp){
    static int hx=-999, hy=-999;
    int x=(int)(GET_X_LPARAM(lp)/sc), y=(int)(GET_Y_LPARAM(lp)/sc);
    switch(m){
    case WM_MOUSEMOVE: { TRACKMOUSEEVENT te={sizeof te,TME_LEAVE,d,0}; TrackMouseEvent(&te); }
        hx=x; hy=y; InvalidateRect(d,0,0); return 0;
    case WM_MOUSELEAVE: hx=hy=-999; InvalidateRect(d,0,0); return 0;
    case WM_LBUTTONDOWN:
        if(x>=DW-40&&y<36){ CloseDone(d,2); return 0; }
        if(x>=24&&x<416&&y>=194&&y<230){ closeChk=!closeChk; InvalidateRect(d,0,0); return 0; }
        if(y>=144&&y<184) for(int i=0;i<3;i++) if(x>=24+i*134&&x<148+i*134){ CloseDone(d,i); return 0; }
        ReleaseCapture(); SendMessage(d,WM_NCLBUTTONDOWN,HTCAPTION,0); return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE) CloseDone(d,2);
        else if(wp==VK_RETURN) CloseDone(d,closeSel);
        else { if(wp==VK_SPACE) closeChk=!closeChk;
            else if(wp==VK_TAB||wp==VK_RIGHT) closeSel=(closeSel+1)%3;
            else if(wp==VK_LEFT) closeSel=(closeSel+2)%3;
            InvalidateRect(d,0,0); }
        return 0;
    case WM_CLOSE: CloseDone(d,2); return 0;
    case WM_DESTROY: closeWin=0; hx=hy=-999; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC h=BeginPaint(d,&ps); RECT r; GetClientRect(d,&r);
        HDC mem=CreateCompatibleDC(h); HBITMAP b=CreateCompatibleBitmap(h,r.right,r.bottom); HGDIOBJ ob=SelectObject(mem,b);
        SetBkMode(mem,TRANSPARENT); SetGraphicsMode(mem,GM_ADVANCED);
        XFORM t={sc,0,0,sc,0,0}; SetWorldTransform(mem,&t);
        mx=hx; my=hy; ClosePaint(mem); mx=my=-999;
        XFORM one={1,0,0,1,0,0}; SetWorldTransform(mem,&one);
        BitBlt(h,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);
        SelectObject(mem,ob); DeleteObject(b); DeleteDC(mem); EndPaint(d,&ps); return 0; }
    }
    return DefWindowProc(d,m,wp,lp);
}
static void CloseAsk(HWND w){
    static int reg;
    if(closeWin){ SetForegroundWindow(closeWin); return; }
    if(!reg){ WNDCLASS c={0}; c.style=CS_DROPSHADOW; c.lpfnWndProc=CloseProc; c.hInstance=GetModuleHandle(0);
        c.hCursor=LoadCursor(0,IDC_ARROW); c.hIcon=appIcon; c.lpszClassName=L"FXClose"; RegisterClass(&c); reg=1; }
    if(IsIconic(w)) ShowWindow(w,SW_RESTORE);
    RECT r; GetWindowRect(w,&r); int cw=(int)(DW*sc), ch=(int)(DH*sc);
    closeSel=closeChk=0;
    closeWin=CreateWindowEx(WS_EX_APPWINDOW|(cf.top?WS_EX_TOPMOST:0),L"FXClose",L"FX Control",WS_POPUP,(r.left+r.right-cw)/2,(r.top+r.bottom-ch)/2,cw,ch,w,0,GetModuleHandle(0),0);
    if(!closeWin) return;
    DWORD round=2; COLORREF edge=Mix(CARD,ACC,.55); /* Windows 11: yuvarlak köşe ve vurgu çerçevesi */
    DwmSetWindowAttribute(closeWin,33,&round,sizeof round); DwmSetWindowAttribute(closeWin,34,&edge,sizeof edge);
    ShowWindow(w,SW_HIDE); ShowWindow(closeWin,SW_SHOW); SetForegroundWindow(closeWin);
}
static LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM wp,LPARAM lp){
    int x=(int)(GET_X_LPARAM(lp)/sc)-170, y=(int)(GET_Y_LPARAM(lp)/sc);
    if(tbMsg&&m==tbMsg){ Shell_NotifyIcon(NIM_ADD,&ni); }
    switch(m){
    case WM_APP: {
        static int was=0; static ULONGLONG over; static int warned;
        Sample(); AppTick();
        { static int last=-1; SYSTEM_POWER_STATUS ps={0}; GetSystemPowerStatus(&ps);
          if(!cf.acAuto) last=-1;
          else if(ps.ACLineStatus<2&&ps.ACLineStatus!=last){ last=ps.ACLineStatus; cf.perf=last?cf.acp:cf.dcp; chgDirty=1; Cfg_(1); Apply(); } }
        { static int last=-1; SYSTEM_POWER_STATUS ps={0}; GetSystemPowerStatus(&ps);
          if(!cf.scr) last=-1; else if(ps.ACLineStatus<2&&ps.ACLineStatus!=last){ last=ps.ACLineStatus; SetHz(last); } }
        if(page==4&&IsWindowVisible(w)) Monitor();
        {
            ni.uFlags=NIF_ICON|NIF_TIP;
            swprintf(ni.szTip,64,L"FX Control  CPU %d°  GPU %d°",temp[0],temp[1]);
            if(hot && !was){ ni.uFlags|=NIF_INFO; wcscpy(ni.szInfoTitle,L"FX Control");
                wcscpy(ni.szInfo,L_(L"Aşırı ısınma: kontrol BIOS'a geçti",L"Overheating: BIOS took control")); }
            int mt=temp[0]>temp[1]?temp[0]:temp[1];
            if(!cf.alert||mt<cf.alert){ over=0; if(mt<cf.alert-5||!cf.alert) warned=0; }
            else if(!over) over=GetTickCount64();
            if(over&&!warned&&GetTickCount64()-over>10000){ warned=1; ni.uFlags|=NIF_INFO; wcscpy(ni.szInfoTitle,L"FX Control");
                swprintf(ni.szInfo,200,L_(L"Sıcaklık %d°C’ye ulaştı",L"Temperature reached %d°C"),mt); }
            TrayTemp();
            Shell_NotifyIcon(NIM_MODIFY,&ni);
        }
        was=hot; InvalidateRect(w,0,0); return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: Click(w,x,y); InvalidateRect(w,0,0); UpdateWindow(w); return 0;
    case WM_TIMER:
        KbTick();
        if(IsWindowVisible(w)&&!IsIconic(w)&&page==4){ tick++; for(int f=0;f<2;f++) ang[f]+=rpm[f]/9000.0; InvalidateRect(w,0,0); }
        return 0;
    case WM_MOUSELEAVE: mx=my=-999; InvalidateRect(w,0,0); return 0;
    case WM_MOUSEMOVE:
        { TRACKMOUSEEVENT te={sizeof te,TME_LEAVE,w,0}; TrackMouseEvent(&te); }
        if(x<0||mx<0){ mx=x; my=y; InvalidateRect(w,0,0); } else { mx=x; my=y; } if(drag>=0) Drag(x,y); InvalidateRect(w,0,0); return 0;
    case WM_LBUTTONUP: if(drag>=0) ReleaseCapture(); InvalidateRect(w,0,0); return 0;
    case WM_CAPTURECHANGED: if(drag>=0){ drag=-1; Changed(); } return 0;
    case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND){ asleep=1; EcAuto(); }
        if(wp==PBT_APMRESUMEAUTOMATIC){ asleep=0; chgDirty=1; if(cf.kbUse) InterlockedExchange(&kbDirty,1); Apply(); }
        return TRUE;
    case WM_CLOSE: {
        if(cf.closeAct==1){ ShowWindow(w,SW_HIDE); return 0; }
        if(cf.closeAct==2){ DestroyWindow(w); return 0; }
        CloseAsk(w); return 0;
    }
    case WM_HOTKEY: cf.mode=(cf.mode+1)%7; cf.hold=1; fault=0; Cfg_(1); Apply(); InvalidateRect(w,0,0); return 0;
    case WM_APP+2: RunFnAction(w,(int)lp,(int)wp); return 0;
    case WM_APP+3: RunCamAct((int)wp,(int)lp); InvalidateRect(w,0,0); return 0;
    case WM_INPUT: {
        UINT sz=0; GetRawInputData((HRAWINPUT)lp,RID_INPUT,0,&sz,sizeof(RAWINPUTHEADER));
        if(sz>0&&sz<=256){ BYTE buf[256]; RAWINPUT *rw=(RAWINPUT*)buf;
            if(GetRawInputData((HRAWINPUT)lp,RID_INPUT,buf,&sz,sizeof(RAWINPUTHEADER))==sz&&rw->header.dwType==RIM_TYPEHID&&rw->data.hid.dwSizeHid>=2){
                for(DWORD c=0;c<rw->data.hid.dwCount;c++){
                    BYTE *p=rw->data.hid.bRawData+c*rw->data.hid.dwSizeHid;
                    BYTE k=(p[0]==0x5A||p[0]==0x5D)?p[1]:p[0];
                    if(!k) continue;
                    swprintf(lastKeyDbg,32,L"HID: 0x%02X",k);
                    if(k==0xC5||k==0x31) RunFnAction(w,0,cf.fnBind[0]);
                    else if(k==0xC4||k==0x32) RunFnAction(w,1,cf.fnBind[1]);
                    else if(k==0x7C) RunFnAction(w,2,cf.fnBind[2]);
                    else if(k==0x7E||k==0x4E) RunFnAction(w,3,cf.fnBind[3]);
                    else if(k==0x8A) RunFnAction(w,4,cf.fnBind[4]);
                    else if(k==0x9D||k==0x5C) RunFnAction(w,5,cf.fnBind[5]);
                    else if(k==0xAE||k==0x22) RunFnAction(w,7,cf.fnBindEx[1]);
                    else if(k==0x10||k==0x20) RunFnAction(w,11,cf.fnBindEx2[1]);
                    else if(k==0x11||k==0x21) RunFnAction(w,12,cf.fnBindEx2[2]);
                    else if(k==0x6C||k==0x77) RunFnAction(w,13,cf.fnBindEx2[3]);
                    else if(extTab==1) InvalidateRect(w,0,0);
                }
            }
        }
        return 0;
    }
    case WM_APP+1:
        if(lp==WM_LBUTTONUP&&closeWin) SetForegroundWindow(closeWin);
        else if(lp==WM_LBUTTONUP){ ShowWindow(w,SW_SHOW); ShowWindow(w,SW_RESTORE); SetForegroundWindow(w); }
        else if(lp==WM_RBUTTONUP) TrayMenu(w);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC h=BeginPaint(w,&ps); RECT r; GetClientRect(w,&r);
        static HDC mem; static HBITMAP b; static int mw, mh;
        if(!mem){ mem=CreateCompatibleDC(h); SetBkMode(mem,TRANSPARENT); SetGraphicsMode(mem,GM_ADVANCED); }
        if(r.right!=mw||r.bottom!=mh){
            if(b) DeleteObject(b);
            b=CreateCompatibleBitmap(h,r.right,r.bottom); SelectObject(mem,b); mw=r.right; mh=r.bottom;
        }
        XFORM t={sc,0,0,sc,sc*170,0}, one={1,0,0,1,0,0};
        SetWorldTransform(mem,&t); Paint(mem); SetWorldTransform(mem,&one);
        BitBlt(h,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);
        EndPaint(w,&ps); return 0; }
    case WM_QUERYENDSESSION: Stop(); return TRUE;
    case WM_ENDSESSION: if(!wp){ quit=0; CloseHandle(worker); worker=CreateThread(0,0,Worker,w,0,0); } return 0;
    case WM_DESTROY: CamToggle(w,0); MicPeak(0); if(kbHook) UnhookWindowsHookEx(kbHook); Shell_NotifyIcon(NIM_DELETE,&ni); Stop(); PostQuitMessage(0); return 0;
    }
    return DefWindowProc(w,m,wp,lp);
}
static LRESULT CALLBACK KbHook(int code,WPARAM wp,LPARAM lp){
    if(code==HC_ACTION&&(wp==WM_KEYDOWN||wp==WM_SYSKEYDOWN)){
        KBDLLHOOKSTRUCT *k=(KBDLLHOOKSTRUCT*)lp;
        if(!(k->flags&LLKHF_INJECTED)){
            int idx=-1, ca=(GetAsyncKeyState(VK_CONTROL)&0x8000)&&(GetAsyncKeyState(VK_LMENU)&0x8000)&&!(GetAsyncKeyState(VK_RMENU)&0x8000);
            if(ca&&k->vkCode=='1') idx=17;
            else if(ca&&k->vkCode=='2') idx=18;
            else if(ca&&k->vkCode=='3') idx=19;
            else if(k->vkCode==VK_VOLUME_DOWN) idx=0;
            else if(k->vkCode==VK_VOLUME_UP) idx=1;
            else if(k->vkCode==VK_F20) idx=2;
            else if(k->vkCode==VK_LAUNCH_APP2) idx=5;
            else if(k->vkCode==VK_VOLUME_MUTE) idx=6;
            else if(k->vkCode==VK_SNAPSHOT) idx=8;
            else if(k->vkCode==VK_MEDIA_PLAY_PAUSE) idx=9;
            else if(k->vkCode==VK_SLEEP) idx=14;
            else if(k->vkCode==VK_MEDIA_NEXT_TRACK) idx=15;
            else if(k->vkCode==VK_MEDIA_PREV_TRACK) idx=16;
            if(idx>=0){
                swprintf(lastKeyDbg,32,L"VK: 0x%02X",(unsigned)k->vkCode);
                static const int DEF[20]={1,2,3,4,5,6,10,8,0,16,15,11,12,18,32,22,23,0,0,0};
                int act=*BindPtr(idx);
                if(act!=DEF[idx]){ PostMessage(mainW,WM_APP+2,act,idx); return 1; }
                if(extTab==1) PostMessage(mainW,WM_APP+2,0,-1);
            }
        }
    }
    return CallNextHookEx(kbHook,code,wp,lp);
}
static int Ui(HINSTANCE hi){
    SetProcessDPIAware();
    HDC d=GetDC(0); sc=GetDeviceCaps(d,LOGPIXELSX)/96.0f; ReleaseDC(0,d);
    RECT wa; SystemParametersInfo(SPI_GETWORKAREA,0,&wa,0);
    float fit=(wa.bottom-wa.top)/740.0f; if(sc>fit) sc=fit; /* küçük ekrana sığdır */
    Cfg_(0); LoadAp(); eco=Dsts(0x00090020); kbDirty=cf.kbUse; chgDirty=1; wake=CreateEvent(0,FALSE,FALSE,0);
    WNDCLASS c={0}; c.style=CS_DBLCLKS; c.lpfnWndProc=Proc; c.hInstance=hi; c.lpszClassName=L"FX506Fan";
    c.hCursor=LoadCursor(0,IDC_ARROW); appIcon=LoadIcon(hi,MAKEINTRESOURCE(1)); if(!appIcon) appIcon=LoadIcon(0,IDI_APPLICATION); c.hIcon=appIcon; RegisterClass(&c);
    DWORD st=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX; RECT r={0,0,(int)(930*sc),(int)(690*sc)};
    AdjustWindowRect(&r,st,0);
    HWND w=CreateWindow(c.lpszClassName,L"FX Control",st,CW_USEDEFAULT,0,r.right-r.left,r.bottom-r.top,0,0,hi,0);
    ni.cbSize=sizeof ni; ni.hWnd=w; ni.uID=1; ni.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    ni.uCallbackMessage=WM_APP+1; ni.hIcon=c.hIcon; wcscpy(ni.szTip,L"FX Control");
    ChangeWindowMessageFilterEx(w,WM_APP+1,MSGFLT_ALLOW,0);
    BOOL dark=!cf.light; DwmSetWindowAttribute(w,20,&dark,sizeof dark);
    int added=Shell_NotifyIcon(NIM_ADD,&ni);
    if(cf.top) SetWindowPos(w,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
    if(!startTray) ShowWindow(w,SW_SHOW);
    else if(!added) ShowWindow(w,SW_SHOWMINNOACTIVE);
    tbMsg=RegisterWindowMessage(L"TaskbarCreated"); ChangeWindowMessageFilterEx(w,tbMsg,MSGFLT_ALLOW,0); Visual();
    RegisterHotKey(w,1,MOD_CONTROL|MOD_ALT,'M');
    mainW=w; kbHook=SetWindowsHookEx(WH_KEYBOARD_LL,KbHook,hi,0);
    if(cf.cam) CamToggle(w,1);
    { RAWINPUTDEVICE rid={0xFF31,0,RIDEV_PAGEONLY|RIDEV_INPUTSINK,w}; RegisterRawInputDevices(&rid,1,sizeof rid); }
    WNDCLASS o={0}; o.lpfnWndProc=OvlProc; o.hInstance=hi; o.lpszClassName=L"FXOvl"; RegisterClass(&o);
    ovl=CreateWindowEx(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_LAYERED|WS_EX_NOACTIVATE,o.lpszClassName,L"",WS_POPUP,wa.right-(int)(180*sc),wa.top+10,(int)(170*sc),(int)(30*sc),0,0,hi,0);
    SetLayeredWindowAttributes(ovl,0,210,LWA_ALPHA); if(cf.opt[O_OVL]) ShowWindow(ovl,SW_SHOWNOACTIVATE);
    worker=CreateThread(0,0,Worker,w,0,0); SetTimer(w,1,60,0);
    MSG m; while(GetMessage(&m,0,0,0)>0){ TranslateMessage(&m); DispatchMessage(&m); }
    return 0;
}

/* ---------- bekçi ve yükseltme ---------- */
static int Guard(void){
    wchar_t exe[MAX_PATH], cmd[MAX_PATH+32];
    GetModuleFileName(0,exe,MAX_PATH); swprintf(cmd,MAX_PATH+32,L"\"%ls\" --ui%ls",exe,startTray?L" --tray":L"");
    STARTUPINFO si={sizeof si}; PROCESS_INFORMATION pi;
    si.lpDesktop=L"winsta0\\default";
    if(!CreateProcess(exe,cmd,0,0,FALSE,0,0,0,&si,&pi)) return 1;
    HANDLE h[2]={pi.hProcess,hb}; DWORD r;
    /* arayüz 15 sn yanıt vermezse kapat */
    while((r=WaitForMultipleObjects(2,h,FALSE,15000))==WAIT_OBJECT_0+1);
    if(r!=WAIT_OBJECT_0){ TerminateProcess(pi.hProcess,1); WaitForSingleObject(pi.hProcess,3000); }
    EcAuto(); return 0;
}
static int IsAdmin(void){
    HANDLE t; TOKEN_ELEVATION e={0}; DWORD n;
    if(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&t)){ GetTokenInformation(t,TokenElevation,&e,sizeof e,&n); CloseHandle(t); }
    return e.TokenIsElevated;
}
static int Elevate(void){
    HANDLE me,tok,dup; TOKEN_PRIVILEGES tp={1};
    if(OpenProcessToken(GetCurrentProcess(),TOKEN_ADJUST_PRIVILEGES,&me)){
        LookupPrivilegeValue(0,SE_DEBUG_NAME,&tp.Privileges[0].Luid);
        tp.Privileges[0].Attributes=SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(me,0,&tp,0,0,0); CloseHandle(me);
    }
    DWORD ses=0,s; ProcessIdToSessionId(GetCurrentProcessId(),&ses);
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32 e={sizeof e};
    for(BOOL ok=Process32First(snap,&e); ok; ok=Process32Next(snap,&e)){
        if(_wcsicmp(e.szExeFile,L"winlogon.exe")||!ProcessIdToSessionId(e.th32ProcessID,&s)||s!=ses) continue;
        HANDLE p=OpenProcess(PROCESS_QUERY_INFORMATION,0,e.th32ProcessID);
        if(!p) continue;
        if(OpenProcessToken(p,TOKEN_DUPLICATE|TOKEN_QUERY,&tok) &&
           DuplicateTokenEx(tok,MAXIMUM_ALLOWED,0,SecurityImpersonation,TokenPrimary,&dup)){
            wchar_t exe[MAX_PATH], cmd[MAX_PATH+32];
            GetModuleFileName(0,exe,MAX_PATH); swprintf(cmd,MAX_PATH+32,L"\"%ls\" --guard%ls",exe,startTray?L" --tray":L"");
            STARTUPINFO si={sizeof si}; PROCESS_INFORMATION pi;
            si.lpDesktop=L"winsta0\\default";
            if(CreateProcessWithTokenW(dup,0,exe,cmd,0,0,0,&si,&pi)) return 0;
        }
    }
    MessageBox(0,L"SYSTEM yetkisi alınamadı. Yönetici olarak çalıştırın.\nCould not get SYSTEM rights. Run as administrator.",L"FX Control",MB_ICONERROR);
    return 1;
}
int WINAPI wWinMain(HINSTANCE hi,HINSTANCE prev,PWSTR args,int show){
    (void)prev;(void)show;
    ecMx=CreateMutex(0,FALSE,L"Global\\TufFanControl_EcHw_Mutex");
    hb=CreateEvent(0,FALSE,FALSE,HB_NAME);
    startTray=wcsstr(args,L"--tray")!=0;
    if(wcsstr(args,L"--ui")) return Ui(hi);
    if(wcsstr(args,L"--guard")){
        CreateMutex(0,TRUE,L"Global\\FX506Fan_Single");
        if(GetLastError()==ERROR_ALREADY_EXISTS) return 0;
        return Guard();
    }
    HWND old=FindWindow(L"FX506Fan",0);
    if(old){ if(!startTray) PostMessage(old,WM_APP+1,0,WM_LBUTTONUP); return 0; }
    if(!IsAdmin()){
        wchar_t exe[MAX_PATH]; GetModuleFileName(0,exe,MAX_PATH);
        ShellExecute(0,L"runas",exe,args,0,SW_SHOWNORMAL); return 0;
    }
    return Elevate();
}
