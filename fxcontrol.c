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
typedef struct { int ver, lang, mode, man[2], curve[2][NP], stop, start, cut, back, kbUse, br, fx, rgb[3], spd, ct[2][NP], ramp, safe, light, target, prof[3][2][2][NP], chg, autorun, tc[3][3], tw, th, opt[7], ns, ne, perf, gv, hold, theme, acAuto, acp, dcp; } Cfg;
static volatile int asleep, fault; static UINT tbMsg;
static Cfg cf={2,0,M_AUTO,{40,40},{{0,20,30,45,65,85,100},{0,20,30,45,65,85,100}},50,60,85,75,0,3,0,{255,122,24},1,{{30,40,50,60,70,80,90},{30,40,50,60,70,80,90}},0,1,0,70};
static int armed, peak[2]; static int zone, kbState, cpuUse, ramUse, hist[2][120]; static ULONGLONG boostEnd; static HWND ovl;
enum { O_GAME, O_NIGHT, O_POWER, O_LOG, O_OVL, O_IDLE, O_LOWBAT };
static int preset=-1, startTray, saving; static volatile LONG chgDirty; static volatile int busy, failed;
static const int PRE[4][NP]={{0,0,0,0,35,60,100},{0,0,20,30,45,70,100},{0,20,30,45,65,85,100},{30,40,55,70,85,100,100}};
static const int PT[NP]={30,40,50,60,70,80,90};
static volatile LONG kbDirty; static volatile int kbOk=1; static int page=4;
static volatile int temp[2], rpm[2], duty[2], linkOk=1, hot, idle, dirty=1, quit;
static HANDLE wake, worker;
static int tab, drag=-1;
static float sc=1;

static int Clamp(int v,int a,int b){ return v<a?a:v>b?b:v; }
static void Fix(void){
    cf.tw=Clamp(cf.tw,35,85); cf.th=Clamp(cf.th,cf.tw+1,95); cf.ns=(cf.ns+24)%24; cf.ne=(cf.ne+24)%24; cf.perf=Clamp(cf.perf,0,3); cf.gv=Clamp(cf.gv,0,8); cf.hold=!!cf.hold; cf.theme=Clamp(cf.theme,0,5); if(cf.light&&!cf.theme) cf.theme=1; cf.light=cf.theme==1; cf.acAuto=!!cf.acAuto; cf.acp=Clamp(cf.acp,0,3); cf.dcp=Clamp(cf.dcp,0,3);
    cf.br=Clamp(cf.br,0,3); cf.fx=Clamp(cf.fx,0,9); cf.spd=Clamp(cf.spd,0,2);
    for(int i=0;i<3;i++) cf.rgb[i]=Clamp(cf.rgb[i],0,255);
    cf.lang&=1; cf.mode=Clamp(cf.mode,0,6); cf.ramp=Clamp(cf.ramp,0,2); cf.safe=!!cf.safe; cf.light=!!cf.light; cf.target=Clamp(cf.target,55,85);
    for(int f=0;f<2;f++) for(int i=0;i<NP;i++) cf.ct[f][i]=Clamp(cf.ct[f][i],30,100);
    cf.stop=Clamp(cf.stop,30,70); cf.start=Clamp(cf.start,cf.stop+3,80);
    cf.cut=Clamp(cf.cut,70,90); cf.back=Clamp(cf.back,50,cf.cut-5);
    for(int f=0;f<2;f++){ cf.man[f]=Clamp(cf.man[f],0,100);
        for(int i=0;i<NP;i++) cf.curve[f][i]=Clamp(cf.curve[f][i],0,100); }
}
static Cfg def;
static void Cfg_(int save){
    if(!save) for(int p=0;p<3;p++) for(int f=0;f<2;f++) for(int i=0;i<NP;i++){
        cf.prof[p][f][0][i]=30+10*i; cf.prof[p][f][1][i]=PRE[p==0?3:p==1?1:2][i]; }
    if(!save){ static const int D[3][3]={{0,120,255},{255,122,0},{255,0,0}}; memcpy(cf.tc,D,sizeof D); cf.tw=60; cf.th=75; cf.ns=23; cf.ne=7; }
    if(!save){ cf.acp=2; cf.dcp=1; }
    if(!save) def=cf;
    HKEY k; Cfg t=cf; DWORD n=sizeof t;
    if(RegCreateKeyEx(HKEY_LOCAL_MACHINE,L"SOFTWARE\\FXControl",0,0,0,KEY_READ|KEY_WRITE,0,&k,0)) return;
    if(save) RegSetValueEx(k,L"cfg",0,REG_BINARY,(BYTE*)&cf,sizeof cf);
    else if(!RegQueryValueEx(k,L"cfg",0,0,(BYTE*)&t,&n) && t.ver==2){ cf=t; Fix(); }
    RegCloseKey(k);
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
            if(m==M_OFF || (idle && m!=M_MAX)) want=0;
            else if(m==M_MAX) want=100;
            else if(m==M_MANUAL) want=cf.man[f];
            else if(m==M_TARGET) want=Clamp(cur[f]+Clamp((t-cf.target)*2,-down,up),20,100);
            else {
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
               : cf.opt[O_IDLE]&&GetTickCount()-li.dwTime>60000 ? 2 : cf.opt[O_NIGHT]&&Night() ? 3 : 0;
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
 {RGB(18,18,18),RGB(29,29,29),RGB(60,60,60),RGB(236,239,246),RGB(150,150,150),RGB(224,190,96)},
 {RGB(243,241,236),RGB(255,255,255),RGB(230,227,219),RGB(33,31,28),RGB(112,108,100),RGB(204,154,40)},
 {RGB(20,8,10),RGB(36,15,19),RGB(78,36,42),RGB(255,236,238),RGB(180,132,138),RGB(255,72,84)},
 {RGB(7,16,30),RGB(14,29,51),RGB(34,60,96),RGB(228,242,255),RGB(128,162,196),RGB(60,185,255)},
 {RGB(5,14,8),RGB(10,26,16),RGB(28,62,40),RGB(220,255,230),RGB(120,172,136),RGB(50,224,110)},
 {RGB(18,10,32),RGB(32,20,54),RGB(66,46,102),RGB(242,234,255),RGB(166,146,200),RGB(186,134,255)}};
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
static void Box(HDC h,int x,int y,int w,int ht,int rad,COLORREF c){
    SelectObject(h,GetStockObject(DC_BRUSH)); SelectObject(h,GetStockObject(NULL_PEN));
    SetDCBrushColor(h,c); RoundRect(h,x,y,x+w+1,y+ht+1,rad,rad);
}
static void Text(HDC h,const wchar_t*s,int x,int y,int w,int ht,int size,int bold,COLORREF c,UINT al){
    HFONT f=CreateFont(-size,0,0,0,bold?700:400,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,face);
    HGDIOBJ o=SelectObject(h,f); RECT r={x,y,x+w,y+ht};
    SetTextColor(h,c); DrawText(h,s,-1,&r,al|DT_VCENTER|DT_SINGLELINE);
    SelectObject(h,o); DeleteObject(f);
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
static void Seg(HDC h,const wchar_t**n,int cnt,int sel,int y){
    Box(h,32,y-4,696,44,18,BG);
    for(int i=0,w=688/cnt;i<cnt;i++){
        if(sel==i) Box(h,36+i*w,y,w,36,14,ACC);
        Text(h,n[i],36+i*w,y,w,36,15,1,sel==i?BG:TXT,DT_CENTER);
    }
}
static const COLORREF SW[]={RGB(255,0,0),RGB(255,122,24),RGB(255,220,0),RGB(0,255,80),RGB(0,220,255),RGB(0,60,255),RGB(170,0,255),RGB(255,255,255)};
static int *Color(void){ return cf.fx==4?cf.tc[zone]:cf.rgb; }
static void PaintKb(HDC h){
    const wchar_t *br[]={L_(L"Kapalı",L"Off"),L_(L"Düşük",L"Low"),L_(L"Orta",L"Medium"),L_(L"Yüksek",L"High")};
    const wchar_t *fx[]={L_(L"Sabit",L"Static"),L_(L"Nefes",L"Breathing"),L_(L"Renk döngüsü",L"Color cycle"),L_(L"Yanıp sönme",L"Strobe"),L_(L"Sıcaklık",L"Temperature")};
    const wchar_t *sp[]={L_(L"Yavaş",L"Slow"),L_(L"Normal",L"Normal"),L_(L"Hızlı",L"Fast")};
    wchar_t s[16];
    Box(h,20,64,720,86,20,CARD); Text(h,L_(L"Parlaklık",L"Brightness"),36,70,300,26,14,1,DIM,DT_LEFT); Seg(h,br,4,cf.br,102);
    Box(h,20,162,720,130,20,CARD); Text(h,L_(L"Efekt",L"Effect"),36,168,300,26,14,1,DIM,DT_LEFT); Seg(h,fx,5,cf.fx,200);
    const wchar_t *sx[]={L_(L"Gökkuşağı",L"Rainbow"),L_(L"Alev",L"Fire"),L_(L"Polis",L"Police"),L_(L"CPU yükü",L"CPU load"),L_(L"Pil",L"Battery")};
    Seg(h,sx,5,cf.fx-5,246);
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
    else { Text(h,L_(L"Efekt hızı",L"Effect speed"),36,518,300,26,14,1,DIM,DT_LEFT); Seg(h,sp,3,cf.spd,550); }
    if(!kbOk) Text(h,L_(L"Klavye ışığı ayarlanamadı",L"Could not set the keyboard light"),20,610,720,24,13,0,ACC,DT_CENTER);
    else if(cf.fx==4) Text(h,L_(L"Bölge seçip rengini belirleyin. Işık, CPU sıcaklığına göre renk değiştirir.",L"Color follows CPU temperature; pick a zone to edit its color"),20,610,720,24,13,0,DIM,DT_CENTER);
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
static void PaintSet(HDC h){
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
    for(int i=0;i<6;i++){ int x=150+i*96; Box(h,x,220,90,36,14,cf.theme==i?TH[i][5]:TH[i][1]); Box(h,x+8,233,10,10,10,TH[i][5]);
        Text(h,th[i],x+18,220,70,36,13,1,cf.theme==i?RGB(13,15,21):TH[i][3],DT_CENTER); }
    Box(h,20,292,720,110,20,CARD); Text(h,L_(L"Pil şarj sınırı",L"Battery charge limit"),36,300,400,26,14,1,ACC,DT_LEFT);
    Seg(h,ch,3,cf.chg==60?0:cf.chg==80?1:cf.chg==100?2:-1,346);
    Box(h,20,414,720,70,20,CARD);
    Box(h,36,430,688,38,14,armed?RED:LINE);
    Text(h,armed?L_(L"Emin misiniz? Onaylamak için tekrar tıklayın",L"Are you sure? Click again to confirm"):L_(L"Ayarları varsayılana döndür",L"Reset settings to default"),36,430,688,38,14,1,TXT,DT_CENTER);
    if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),20,500,720,24,14,0,ACC,DT_CENTER);
}
static void SetClick(HWND w,int x,int y){
    int was=armed; armed=failed=0;
    if(x>=604&&x<724&&y>=108&&y<144){ if(!busy){ busy=1; CloseHandle(CreateThread(0,0,Autorun,(void*)(INT_PTR)!cf.autorun,0,0)); } return; }
    if(x>=478&&x<724&&y>=164&&y<200) cf.lang=x>=604;
    else if(x>=150&&x<726&&y>=220&&y<256){ cf.theme=(x-150)/96; cf.light=cf.theme==1; BOOL d=!cf.light; DwmSetWindowAttribute(w,20,&d,sizeof d); }
    else if(x>=36&&x<723&&y>=346&&y<382){ static const int V[]={60,80,100}; cf.chg=V[(x-36)/229]; chgDirty=1; }
    else if(x>=36&&x<724&&y>=430&&y<468){
        if(!was){ armed=1; return; }
        Cfg k=def; k.lang=cf.lang; k.autorun=cf.autorun; k.chg=cf.chg; k.kbUse=cf.kbUse; cf=k;
        BOOL d=1; DwmSetWindowAttribute(w,20,&d,sizeof d); ShowWindow(ovl,SW_HIDE); kbDirty=1;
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
    for(int i=0;i<9;i++){ int x=20+i%3*244, y=64+i/3*132;
        Box(h,x,y,232,120,20,cf.gv==i?ACC:CARD); Text(h,GV[i],x,y,232,120,22,1,cf.gv==i?RGB(13,15,21):TXT,DT_CENTER); }
    Text(h,failed?L_(L"Ekran modu uygulanamadı",L"Could not apply the screen mode"):L_(L"Uygulama kapanınca ekran normale döner",L"Colors return to normal when the app exits"),20,470,720,24,13,0,DIM,DT_CENTER);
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
static int mx=-999, my=-999, tick; static double ang[2];
static COLORREF Mix(COLORREF a,COLORREF b,double t){ return RGB(GetRValue(a)+(GetRValue(b)-GetRValue(a))*t,GetGValue(a)+(GetGValue(b)-GetGValue(a))*t,GetBValue(a)+(GetBValue(b)-GetBValue(a))*t); }
static void Grad(HDC h,int x,int y,int w,int ht,COLORREF a,COLORREF b){ for(int i=0;i<w;i+=3) Box(h,x+i,y,w-i<3?w-i:3,ht,0,Mix(a,b,(double)i/w)); }
static void Spin(HDC h,int cx,int cy,int r,double a,COLORREF c){
    SelectObject(h,GetStockObject(DC_BRUSH)); SelectObject(h,GetStockObject(NULL_PEN)); SetDCBrushColor(h,c);
    for(int i=0;i<5;i++){ double t=a+i*1.2566; POINT q[3]={{cx,cy},{cx+(int)(r*cos(t)),cy+(int)(r*sin(t))},{cx+(int)(r*cos(t+.75)),cy+(int)(r*sin(t+.75))}}; Polygon(h,q,3); }
    Box(h,cx-4,cy-4,8,8,8,TXT);
}
static void Icon(HDC h,const wchar_t *g,int x,int y,int w,int ht,int size,COLORREF c){ face=L"Segoe MDL2 Assets"; Text(h,g,x,y,w,ht,size,0,c,DT_CENTER); face=L"Segoe UI"; }
static void Section(HDC h,const wchar_t *t,int y){
    for(int i=0;i<3;i++){ HGDIOBJ o=Pen(h,3,RED); MoveToEx(h,22+i*8,y+7,0); LineTo(h,30+i*8,y+19); Unpen(h,o); }
    Text(h,t,56,y,400,26,17,1,TXT,DT_LEFT);
}
static void Row(HDC h,int x,int y,const wchar_t *k,const wchar_t *v,double pct){
    static float sm[16]; int id=((x>200)*8+(y-180)/34)&15;
    sm[id]+=((float)(pct<0?0:pct>1?1:pct)-sm[id])*.2f; int w=(int)(340*sm[id]);
    COLORREF c=y<320?(x<200?RGB(255,128,48):RGB(70,200,110)):(x<200?RGB(40,180,255):RGB(170,100,255));
    Text(h,k,x,y,180,24,14,0,DIM,DT_LEFT); Text(h,v,x+140,y,200,24,14,1,TXT,DT_RIGHT);
    Box(h,x,y+25,340,4,4,LINE);
    if(w>2){ Grad(h,x,y+25,w,4,c,Mix(c,RGB(255,230,120),.6)); int g=(tick*7+id*23)%340; if(g<w-18) Box(h,x+g,y+25,18,4,4,Mix(c,RGB(255,255,255),.75)); }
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
    wchar_t v[64], cpu[96]=L"", gpu[64]=L""; DWORD n=sizeof cpu;
    RegGetValue(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",L"ProcessorNameString",RRF_RT_REG_SZ,0,cpu,&n);
    MultiByteToWideChar(CP_UTF8,0,gName,-1,gpu,64);
    for(int i=0;i<2;i++){ Box(h,10+i*378,138,362,178,18,CARD); Box(h,10+i*378,320,362,116,18,CARD); }
    Box(h,10,490,740,90,18,CARD); Box(h,10,586,740,76,18,CARD);
    Grad(h,10,52,740,56,RGB(110,60,200),RGB(235,100,40));
    Text(h,L"ASUS TUF GAMING F15",24,54,720,30,24,1,RGB(255,255,255),DT_LEFT);
    swprintf(v,64,L"%.60ls",cpu); Text(h,v,24,84,430,20,12,0,RGB(255,240,230),DT_LEFT); Text(h,gpu,450,84,288,20,12,0,RGB(255,240,230),DT_RIGHT);
    for(int f=0;f<2;f++) Spin(h,660+f*56,76,f?17:19,ang[f],RGB(255,255,255));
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
    double tot=0, fr=0; wchar_t d[]=L"C:\\";
    for(;d[0]<=L'Z';d[0]++){ ULARGE_INTEGER a,t,z; if(GetDriveType(d)==DRIVE_FIXED&&GetDiskFreeSpaceEx(d,&a,&t,&z)){ tot+=t.QuadPart/1073741824.0; fr+=z.QuadPart/1073741824.0; } }
    swprintf(v,64,L"%.1f / %.1f GB",tot-fr,tot); Row(h,400,360,L_(L"Depolama",L"Storage"),v,tot?(tot-fr)/tot:0);
    MEMORYSTATUSEX ms={sizeof ms}; GlobalMemoryStatusEx(&ms);
    swprintf(v,64,L"%.1f / %.1f GB",(ms.ullTotalPhys-ms.ullAvailPhys)/1073741824.0,ms.ullTotalPhys/1073741824.0);
    Row(h,400,394,L"RAM",v,ms.dwMemoryLoad/100.0);
    Section(h,L_(L"Çalışma Modu",L"Operating Mode"),460);
    static const wchar_t *G[]={L"\xF0E2",L"\xE708",L"\xEC4A",L"\xE945"};
    static const COLORREF MC[]={RGB(60,150,255),RGB(60,200,120),RGB(255,140,40),RGB(240,70,90)};
    for(int i=0;i<4;i++){ int x=20+i*180, on=cf.perf==i, hov=mx>=x&&mx<x+180&&my>=494&&my<575;
        if(on) Box(h,x,494,180,80,16,Mix(CARD,MC[i],.28+.10*sin(tick*.12)));
        else if(hov) Box(h,x,494,180,80,16,Mix(CARD,MC[i],.14));
        Box(h,x+(on||hov?0:50),574,on||hov?180:80,on?4:2,2,MC[i]);
        Icon(h,G[i],x,hov?499:502,180,36,hov?32:28,MC[i]); Text(h,PM[i][cf.lang],x,542,180,24,15,on,on?TXT:DIM,DT_CENTER); }
    Text(h,L_(L"Ekran kartı (dGPU)",L"Graphics (dGPU)"),20,592,180,44,15,1,TXT,DT_LEFT);
    if(eco<0){
        Text(h,L_(L"Windows yönetiyor (otomatik geçiş)",L"Managed by Windows (automatic switching)"),200,598,536,24,15,1,TXT,DT_LEFT);
        Text(h,L_(L"Bu modelin BIOS’unda dGPU’yu kapatma anahtarı bulunamadı",L"No dGPU power switch found in this model’s BIOS"),200,624,536,22,12,0,DIM,DT_LEFT); }
    else for(int i=0;i<2;i++){ int x=200+i*270, on=eco==i;
        Box(h,x,592,264,44,14,on?ACC:LINE);
        Text(h,gpuBusy&&on?L"…":i?(armed?L_(L"Onaylamak için tekrar tıkla",L"Click again to confirm"):L_(L"Eco (dGPU kapalı)",L"Eco (dGPU off)")):L_(L"Standart",L"Standard"),x,592,264,44,14,1,on?RGB(18,18,18):TXT,DT_CENTER); }
    if(armed) Text(h,L_(L"Önce oyunları kapat. HDMI’ya bağlı ekran kararabilir.",L"Close games first. An HDMI display may go dark."),20,646,720,24,13,0,RED,DT_CENTER);
    else if(failed) Text(h,L_(L"İşlem başarısız oldu",L"The operation failed"),20,646,720,24,13,0,RED,DT_CENTER);
}
/* 5 gökkuşağı, 6 alev, 7 polis, 8 CPU yükü, 9 pil; kalıcı yazmadan (0xB3) */
static void KbTick(void){
    static unsigned n; n++;
    if(!cf.kbUse||cf.fx<5||!cf.br||kbState==1||kbState==2) { kbLast=0; return; }
    int sp=cf.spd+1, r=0,g=0,b=0, v=0; SYSTEM_POWER_STATUS ps={0};
    if(cf.fx==5){ int hue=(n*sp*4)%768, t=hue%256; if(hue<256){ r=255-t; g=t; } else if(hue<512){ g=255-t; b=t; } else { b=255-t; r=t; } }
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
static void Paint(HDC h){
    wchar_t s[64];
    Box(h,-200,-30,990,750,0,BG);
    { static const int V[]={4,0,1,5,6,3,2};
      static const wchar_t *G[]={L"\xE80F",L"\xE9CA",L"\xEA80",L"\xE7F4",L"\xE7F8",L"\xE9D9",L"\xE713"};
      const wchar_t *tn[]={L_(L"Giriş",L"Home"),L"Fan",L_(L"Işıklar",L"Lights"),L_(L"Ekran Ayarları",L"Screen"),L_(L"Kontrol",L"Control"),L_(L"Sistem",L"System"),L_(L"Ayarlar",L"Settings")};
      Box(h,-170,-30,162,750,0,CARD); Text(h,L"FX Control",-150,14,130,36,18,1,TXT,DT_LEFT);
      static const COLORREF IC[]={RGB(255,150,40),RGB(40,180,255),RGB(245,200,40),RGB(70,200,110),RGB(170,100,255),RGB(60,200,190),RGB(240,90,130)};
      Grad(h,-150,54,110,3,RGB(170,100,255),RGB(255,130,40));
      for(int i=0;i<7;i++){ int y=70+i*48, on=page==V[i], hov=mx<0&&my>=y&&my<y+42;
        if(hov&&!on) Box(h,-170,y,162,42,0,Mix(CARD,IC[i],.12));
        if(on){ Grad(h,-170,y,162,42,Mix(CARD,IC[i],.45),CARD); Box(h,-170,y,4,42,0,IC[i]); Text(h,tn[i],20,14,300,36,22,1,TXT,DT_LEFT); }
        Icon(h,G[i],-156,y,28,42,hov?22:18,IC[i]); Text(h,tn[i],-118,y,108,42,14,on,on?TXT:DIM,DT_LEFT); } }
    Text(h,linkOk?L_(L"● Bağlı",L"● Connected"):L_(L"● Bağlantı yok",L"● No connection"),590,14,148,36,13,0,linkOk?RGB(70,210,130):RED,DT_RIGHT);
    if(page==3){ PaintSys(h); return; }
    if(page==2){ PaintSet(h); return; }
    if(page==4){ PaintHome(h); return; }
    if(page==5){ PaintVis(h); return; }
    if(page==6){ PaintCtl(h); return; }
    if(page){ PaintKb(h); return; }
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
    } else if(cf.mode==M_TARGET){
        int v=(cf.target-55)*540/30;
        swprintf(s,64,L"%d°C",cf.target); Text(h,s,20,300,720,60,44,1,ACC,DT_CENTER);
        Box(h,100,385,540,8,8,LINE); Box(h,100,385,v,8,8,ACC); Box(h,89+v,378,22,22,22,ACC);
        Text(h,L_(L"Fanlar bu sıcaklığı korumak için hızını kendisi ayarlar",L"Fans adjust themselves to hold this temperature"),20,430,720,24,14,0,DIM,DT_CENTER);
    } else if(cf.mode==M_SMART || cf.mode==M_MAX){
        Text(h,cf.mode==M_MAX?L"100%":preset>0?pn[preset]:L"…",20,330,720,60,44,1,ACC,DT_CENTER);
        Text(h,cf.mode==M_MAX?L_(L"Her iki fan tam hızda",L"Both fans at full speed"):L_(L"<60° Sessiz  •  60–74° Dengeli  •  75°+ Turbo",L"<60° Silent  •  60–74° Balanced  •  75°+ Turbo"),20,420,720,24,14,0,DIM,DT_CENTER);
    } else {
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
        : idle||cf.mode==M_OFF?L_(L"Fanlar durduruldu",L"Fans stopped")
        : L_(L"Fanlar FX Control tarafından yönetiliyor",L"The program is managing the fans");
    const wchar_t *rn[]={L_(L"Yumuşak",L"Smooth"),L_(L"Hızlı",L"Fast"),L_(L"Anında",L"Instant")};
    Box(h,20,610,354,40,16,cf.safe?ACC:CARD);
    Text(h,cf.safe?L_(L"Sıcaklık koruması: AÇIK",L"Safety cut-in: ON"):L_(L"Koruma: KAPALI (sınır 92°C)",L"Safety: OFF (limit 92°C)"),20,610,354,40,14,1,cf.safe?RGB(13,15,21):TXT,DT_CENTER);
    Box(h,386,610,354,40,16,CARD); swprintf(s,64,L"%ls: %ls",L_(L"Hız geçişi",L"Ramp"),rn[cf.ramp]); Text(h,s,386,610,354,40,14,1,TXT,DT_CENTER);
    Text(h,info,20,658,720,24,13,0,hot||!linkOk?ACC:DIM,DT_CENTER);
}
static void Drag(int x,int y){
    if(page) Color()[drag]=Clamp((x-100)*255/540,0,255);
    else if(cf.mode==M_MANUAL) cf.man[drag]=Clamp((x-100)*100/540,0,100);
    else if(cf.mode==M_TARGET) cf.target=Clamp(55+(x-100)*30/540,55,85);
    else {
        int *c=cf.curve[tab], *t=cf.ct[tab], v=Clamp((466-y)*100/125,0,100);
        c[drag]=v;
        t[drag]=Clamp(30+(x-70)*70/648, drag?t[drag-1]+2:30, drag<NP-1?t[drag+1]-2:100);
        for(int i=0;i<NP;i++) if((i<drag&&c[i]>v)||(i>drag&&c[i]<v)) c[i]=v;
    }
}
static int KbClick(int x,int y){
    int in=x>=36&&x<724;
    if(y>=240){ if(y<292){ if(in&&y>=246&&y<282){ cf.fx=5+Clamp((x-36)/137,0,4); return 1; } return 0; } y-=44; }
    if(in&&y>=102&&y<138) cf.br=(x-36)/172;
    else if(in&&y>=200&&y<236) cf.fx=Clamp((x-36)/137,0,4);
    else if(y>=298&&y<346&&x>=36&&x<564&&(x-36)%66<48){ COLORREF c=SW[(x-36)/66];
        int *cc=Color(); cc[0]=GetRValue(c); cc[1]=GetGValue(c); cc[2]=GetBValue(c); }
    else if(cf.fx==4&&in&&y>=265&&y<293){ zone=Clamp((x-36)/232,0,2); return 0; }
    else if(cf.fx==4&&y>=548&&y<588){ int k=x>=388, r=x-36-k*352, d=r>=0&&r<40?-1:r>=296&&r<336?1:0;
        if(k) cf.th+=d; else cf.tw+=d; Fix(); return d!=0; }
    else if(in&&y>=550&&y<586) cf.spd=Clamp((x-36)/229,0,2);
    else { if(x>=85&&x<=655&&y>=362&&y<486) drag=(y-362)/42; return 0; }
    return 1;
}
static void Changed(void){
    if(page==1){ cf.kbUse=1; InterlockedExchange(&kbDirty,1); }
    Cfg_(1); Apply();
}
static void Click(HWND w,int x,int y){
    if(x<0){ static const int V[]={4,0,1,5,6,3,2}; if(y>=70&&y<406){ page=V[(y-70)/48]; armed=saving=failed=0; if(page==6){ Bright(0); Wifi(-1); } } return; }
    if(page==6){ CtlClick(x,y); return; }
    if(page==3){ SysClick(w,x,y); return; }
    if(page==2){ SetClick(w,x,y); Visual(); return; }
    if(page==4&&y>=592&&y<636&&x>=200&&x<734){ int off=x>=470, was=armed; armed=failed=0;
        if(eco<0||gpuBusy||off==eco) return;
        if(off&&!was){ armed=1; return; }
        SetGpu(off); return; }
    if(page==4){ armed=0; if(y>=494&&y<575&&x>=20&&x<740){ cf.perf=(x-20)/180; chgDirty=1; Cfg_(1); Apply(); } return; }
    if(page==5){ if(x>=20&&x<740&&y>=64&&y<460){ cf.gv=(y-64)/132*3+(x-20)/244; Visual(); Cfg_(1); } return; }
    if(page){ if(KbClick(x,y)) Changed(); else if(drag>=0){ SetCapture(w); Drag(x,y); } return; }
    if(y>=226&&y<270&&x>=24&&x<738) { cf.mode=Clamp((x-24)/102,0,6); cf.hold=1; fault=0; }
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
static LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM wp,LPARAM lp){
    int x=(int)(GET_X_LPARAM(lp)/sc)-170, y=(int)(GET_Y_LPARAM(lp)/sc);
    if(tbMsg&&m==tbMsg){ Shell_NotifyIcon(NIM_ADD,&ni); }
    switch(m){
    case WM_APP: {
        static int was=0;
        Sample();
        { static int last=-1; SYSTEM_POWER_STATUS ps={0}; GetSystemPowerStatus(&ps);
          if(!cf.acAuto) last=-1;
          else if(ps.ACLineStatus<2&&ps.ACLineStatus!=last){ last=ps.ACLineStatus; cf.perf=last?cf.acp:cf.dcp; chgDirty=1; Cfg_(1); Apply(); } }
        if(page==4&&IsWindowVisible(w)) Monitor();
        {
            ni.uFlags=NIF_ICON|NIF_TIP;
            swprintf(ni.szTip,64,L"FX Control  CPU %d°  GPU %d°",temp[0],temp[1]);
            if(hot && !was){ ni.uFlags|=NIF_INFO; wcscpy(ni.szInfoTitle,L"FX Control");
                wcscpy(ni.szInfo,L_(L"Aşırı ısınma: kontrol BIOS'a geçti",L"Overheating: BIOS took control")); }
            Shell_NotifyIcon(NIM_MODIFY,&ni);
            
        }
        was=hot; InvalidateRect(w,0,0); return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: Click(w,x,y); InvalidateRect(w,0,0); return 0;
    case WM_TIMER:
        KbTick();
        if(IsWindowVisible(w)&&!IsIconic(w)&&page==4){ tick++; for(int f=0;f<2;f++) ang[f]+=rpm[f]/9000.0; InvalidateRect(w,0,0); }
        return 0;
    case WM_MOUSELEAVE: mx=my=-999; InvalidateRect(w,0,0); return 0;
    case WM_MOUSEMOVE:
        { TRACKMOUSEEVENT te={sizeof te,TME_LEAVE,w,0}; TrackMouseEvent(&te); }
        if(x<0||mx<0){ mx=x; my=y; InvalidateRect(w,0,0); } else { mx=x; my=y; } if(drag>=0){ Drag(x,y); InvalidateRect(w,0,0); } return 0;
    case WM_LBUTTONUP: if(drag>=0) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: if(drag>=0){ drag=-1; Changed(); } return 0;
    case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND){ asleep=1; EcAuto(); }
        if(wp==PBT_APMRESUMEAUTOMATIC){ asleep=0; chgDirty=1; if(cf.kbUse) InterlockedExchange(&kbDirty,1); Apply(); }
        return TRUE;
    case WM_SYSCOMMAND:
        if((wp&0xFFF0)==SC_MINIMIZE){ ShowWindow(w,SW_HIDE); return 0; }
        break;
    case WM_HOTKEY: cf.mode=(cf.mode+1)%7; cf.hold=1; fault=0; Cfg_(1); Apply(); InvalidateRect(w,0,0); return 0;
    case WM_APP+1:
        if(lp==WM_LBUTTONUP){ ShowWindow(w,SW_SHOW); ShowWindow(w,SW_RESTORE); SetForegroundWindow(w); }
        else if(lp==WM_RBUTTONUP) TrayMenu(w);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC h=BeginPaint(w,&ps); RECT r; GetClientRect(w,&r);
        HDC mem=CreateCompatibleDC(h); HBITMAP b=CreateCompatibleBitmap(h,r.right*2,r.bottom*2);
        HGDIOBJ o=SelectObject(mem,b); SetBkMode(mem,TRANSPARENT);
        XFORM t={sc*2,0,0,sc*2,sc*340,0}, one={1,0,0,1,0,0};
        SetGraphicsMode(mem,GM_ADVANCED); SetWorldTransform(mem,&t); Paint(mem); SetWorldTransform(mem,&one);
        SetStretchBltMode(h,HALFTONE); SetBrushOrgEx(h,0,0,0);
        StretchBlt(h,0,0,r.right,r.bottom,mem,0,0,r.right*2,r.bottom*2,SRCCOPY);
        SelectObject(mem,o); DeleteObject(b); DeleteDC(mem); EndPaint(w,&ps); return 0; }
    case WM_QUERYENDSESSION: Stop(); return TRUE;
    case WM_ENDSESSION: if(!wp){ quit=0; CloseHandle(worker); worker=CreateThread(0,0,Worker,w,0,0); } return 0;
    case WM_DESTROY: Shell_NotifyIcon(NIM_DELETE,&ni); Stop(); PostQuitMessage(0); return 0;
    }
    return DefWindowProc(w,m,wp,lp);
}
static int Ui(HINSTANCE hi){
    SetProcessDPIAware();
    HDC d=GetDC(0); sc=GetDeviceCaps(d,LOGPIXELSX)/96.0f; ReleaseDC(0,d);
    RECT wa; SystemParametersInfo(SPI_GETWORKAREA,0,&wa,0);
    float fit=(wa.bottom-wa.top)/740.0f; if(sc>fit) sc=fit; /* küçük ekrana sığdır */
    Cfg_(0); eco=Dsts(0x00090020); kbDirty=cf.kbUse; chgDirty=1; wake=CreateEvent(0,FALSE,FALSE,0);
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
    if(!startTray) ShowWindow(w,SW_SHOW);
    else if(!added) ShowWindow(w,SW_SHOWMINNOACTIVE);
    tbMsg=RegisterWindowMessage(L"TaskbarCreated"); ChangeWindowMessageFilterEx(w,tbMsg,MSGFLT_ALLOW,0); Visual();
    RegisterHotKey(w,1,MOD_CONTROL|MOD_ALT,'M');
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
