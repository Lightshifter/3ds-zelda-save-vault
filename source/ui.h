#include <math.h>
#include "fonts.h"

typedef uint32_t Color;
#define BG       0x0B2035
#define PANEL    0x12304A
#define PANEL2   0x1B3D58
#define BORDER   0x6D6040
#define WHITE    0xF8EDD2
#define MUTED    0xD2C6A9
#define DIM      0xA9A58F
#define GOLD     0xE5BF70
#define CORAL    0xF29A83
#define PARCH    0xF0E2C0
#define PARCH2   0xE2D0AA
#define INK      0x193047
#define INK2     0x514A38
#define GREEN    0x285F45
#define RED      0x8D382D
typedef struct { int w; Color px[400*240]; } Canvas;
static Canvas top = { .w=400 }, bottom = { .w=320 };

static int clampi(int v,int a,int b){return v<a?a:(v>b?b:v);}
static float clampf(float v,float a,float b){return v<a?a:(v>b?b:v);}
static Color mix(Color a,Color b,int alpha){
    if(alpha<=0)return a;
    if(alpha>=255)return b;
    int r=(((a>>16)&255)*(255-alpha)+((b>>16)&255)*alpha+127)/255;
    int g=(((a>>8)&255)*(255-alpha)+((b>>8)&255)*alpha+127)/255;
    int bl=((a&255)*(255-alpha)+(b&255)*alpha+127)/255;
    return (Color)((r<<16)|(g<<8)|bl);
}
static void blend(Canvas *c,int x,int y,Color col,int a){
    if(x<0||y<0||x>=c->w||y>=240)return;
    Color *p=&c->px[y*400+x];
    *p=mix(*p,col,a);
}
static void rect(Canvas *c,int x,int y,int w,int h,Color col){
    int x0=clampi(x,0,c->w),x1=clampi(x+w,0,c->w);
    int y0=clampi(y,0,240),y1=clampi(y+h,0,240);
    for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++)c->px[j*400+i]=col;
}
static void roundrect(Canvas *c,int x,int y,int w,int h,int r,Color col){
    if(w<=0||h<=0)return;
    if(r*2>w)r=w/2;
    if(r*2>h)r=h/2;
    for(int j=0;j<h;j++)for(int i=0;i<w;i++){
        float dx=0,dy=0;
        if(i<r)dx=r-(i+.5f);else if(i>=w-r)dx=i+.5f-(w-r);
        if(j<r)dy=r-(j+.5f);else if(j>=h-r)dy=j+.5f-(h-r);
        if(dx==0&&dy==0)blend(c,x+i,y+j,col,255);
        else {
            float dist=sqrtf(dx*dx+dy*dy);
            float cov=clampf(r-dist+.5f,0,1);
            if(cov>0)blend(c,x+i,y+j,col,(int)(cov*255));
        }
    }
}
static const Glyph *glyph(int f,unsigned char ch){
    if(ch<32||ch>126)ch='?';
    return &fonts[f].glyphs[ch-32];
}
static int textw(int f,const char *s){
    int w=0;for(;*s;s++)w+=glyph(f,(unsigned char)*s)->advance;return w;
}
/* y is the top of capital letters, giving consistent visual alignment. */
static void text(Canvas *c,int f,int x,int y,Color col,const char *s){
    int baseline=y-glyph(f,'H')->y;
    for(;*s;s++){
        const Glyph *g=glyph(f,(unsigned char)*s);
        for(int j=0;j<g->h;j++)for(int i=0;i<g->w;i++){
            int a=font_pixels[g->offset+j*g->w+i];
            if(a)blend(c,x+g->x+i,baseline+g->y+j,col,a);
        }
        x+=g->advance;
    }
}
static void right(Canvas *c,int f,int x,int y,Color col,const char *s){text(c,f,x-textw(f,s),y,col,s);}
static void center(Canvas *c,int f,int x,int y,Color col,const char *s){text(c,f,x-textw(f,s)/2,y,col,s);}

enum { TAB_LIVE,TAB_BACK };
enum { MODAL_NONE,MODAL_RESTORE,MODAL_DELETE };
enum {
 B_NONE=0,B_LIVE=1,B_BACK,B_ALL,B_SELECTED,B_RESTORE,B_DELETE,B_EXIT,B_RESCAN,B_PREV,B_NEXT,
 B_CONFIRM,B_CANCEL,B_ROW=20
};
typedef struct { int id,x,y,w,h; } Button;
static const Button mainButtons[]={
 {B_LIVE,6,5,151,25},{B_BACK,163,5,151,25},
 {B_ROW,6,34,308,25},{B_ROW+1,6,61,308,25},{B_ROW+2,6,88,308,25},{B_ROW+3,6,115,308,25},
 {B_ALL,6,145,151,28},{B_SELECTED,163,145,151,28},
 {B_RESTORE,6,177,151,28},{B_DELETE,163,177,151,28},
 {B_PREV,6,210,34,25},{B_NEXT,44,210,34,25},{B_RESCAN,84,210,91,25},{B_EXIT,181,210,133,25}
};
static const Button modalButtons[]={
 {B_CONFIRM,12,151,296,36},
 {B_CANCEL,12,194,296,34}
};
static int tab=TAB_LIVE,sel[2]={0,0},page[2]={0,0};
static int modal=MODAL_NONE,pressed=0;
static bool quit=false;
static Plan plan;
static Entry deleteEntry;
static uint64_t holdMs=0;
static bool holdArmed=false;
static int topOffset=0;

static void fit(Canvas *c,int f,int x,int y,int w,Color col,const char *s){
    char b[800];copystr(b,sizeof b,s);
    if(textw(f,b)>w){
        size_t n=strlen(b);
        while(n>0){
            b[--n]=0;
            char t[804];FMT(t,"%s...",b);
            if(textw(f,t)<=w){strcpy(b,t);break;}
        }
    }
    text(c,f,x,y,col,b);
}
static void sizeText(size_t n,char *out,size_t cap){
    if(n<1024)fmt(out,cap,"%u B",(unsigned)n);
    else if(n%1024==0)fmt(out,cap,"%u KB",(unsigned)(n/1024));
    else fmt(out,cap,"%.1f KB",(double)n/1024.0);
}
static void stampText(const char *s,char *out,size_t n,bool seconds){
    if(strlen(s)!=15||!digits(s,8)){copystr(out,n,"Unknown date");return;}
    if(seconds)fmt(out,n,"%.4s-%.2s-%.2s %.2s:%.2s:%.2s",s,s+4,s+6,s+9,s+11,s+13);
    else fmt(out,n,"%.4s-%.2s-%.2s %.2s:%.2s",s,s+4,s+6,s+9,s+11);
}
static int foundCount(void){
    int n=0;for(int i=0;i<live.n;i++)if(live.v[i].state==P_FILE)n++;return n;
}
static List *currentList(void){return tab==TAB_LIVE?&live:&backups;}
static Entry *selected(void){
    List *l=currentList();int i=sel[tab];
    return i>=0&&i<l->n?&l->v[i]:NULL;
}
/* The path a backup will actually be restored to (an older Twilight Princess
   folder that no longer exists maps to /3ds/zeldatp). */
static const char *restoreDest(const Entry *e,char buf[PL]){
    if(e->target[0]&&resolveDestQuiet(e->target,buf))return buf;
    return e->target;
}
static bool backupMatchesLive(const Entry *b,const Entry *l){
    char buf[PL];
    return eqi(b->target,l->path)||eqi(restoreDest(b,buf),l->path);
}
static Entry *liveFor(const Entry *e){
    if(!e)return NULL;
    for(int i=0;i<live.n;i++)if(backupMatchesLive(e,&live.v[i]))return &live.v[i];
    return NULL;
}
static void syncScroll(void){
    for(int t=0;t<2;t++){
        int n=t==TAB_LIVE?live.n:backups.n;
        sel[t]=clampi(sel[t],0,n?n-1:0);
        page[t]=sel[t]/4;
    }
    Entry *e=selected();Entry *l=tab==TAB_LIVE?e:liveFor(e);
    if(l){
        int i=(int)(l-live.v);
        topOffset=(i/4)*4;
        if(live.n>4&&topOffset>live.n-4)topOffset=live.n-4;
    }
    if(topOffset>=live.n)topOffset=0;
}
static void refresh(void){
    char a[PL]="",b[PL]="";
    if(live.n&&sel[0]<live.n)strcpy(a,live.v[sel[0]].path);
    if(backups.n&&sel[1]<backups.n)strcpy(b,backups.v[sel[1]].path);
    scanAll();
    for(int i=0;i<live.n;i++)if(!strcmp(a,live.v[i].path))sel[0]=i;
    for(int i=0;i<backups.n;i++)if(!strcmp(b,backups.v[i].path))sel[1]=i;
    syncScroll();
    if(scanWarnings)logmsg(2,"Some files or folders could not be read (%d).",scanWarnings);
}
static void closeModal(void){
    modal=MODAL_NONE;clearPlan(&plan);holdMs=0;holdArmed=false;pressed=0;
}

static void vaultMark(Canvas *c,int x,int y,int s,Color col){
    /* Original vault-door mark (rounded safe with a dial). */
    roundrect(c,x,y,2*s,2*s,3,col);
    roundrect(c,x+2,y+2,2*s-4,2*s-4,2,BG);
    int cx=x+s, cy=y+s, r=s/2;
    for(int a=0;a<360;a+=6){
        float t=a*3.14159265f/180.0f;
        blend(c,cx+(int)lroundf(r*cosf(t)),cy+(int)lroundf(r*sinf(t)),col,255);
    }
    rect(c,cx-1,cy-1,3,3,col);
    rect(c,cx,y+2,1,r>2?r-2:1,col);
}
static void background(Canvas *c){
    rect(c,0,0,c->w,240,BG);
    for(int x=0;x<c->w;x++){
        int y=2+(int)lroundf(1.0f+sinf(x*.09f));
        blend(c,x,y,0x23445B,255);
    }
    rect(c,0,0,c->w,1,BORDER);
}
static void idBadge(Canvas *c,int x,int y,int w,const Entry *e){
    roundrect(c,x,y,w,17,3,BG);
    center(c,F_BODY,x+w/2,y+3,GOLD,e->id);
}

static void drawTop(void){
    Canvas *c=&top;char b[200],sz[32],dt[40];
    background(c);
    vaultMark(c,10,5,9,GOLD);
    text(c,F_MED,38,7,GOLD,"Zelda Save Vault");
    FMT(b,"%d live  /  %d backup%s",foundCount(),backups.n,backups.n==1?"":"s");
    right(c,F_BODY,390,11,MUTED,b);
    rect(c,8,31,384,1,BORDER);

    Entry *chosen=selected();
    Entry *chosenLive=tab==TAB_LIVE?chosen:liveFor(chosen);
    if(modal==MODAL_RESTORE)chosenLive=liveFor(&plan.backup);

    for(int row=0;row<4;row++){
        int i=topOffset+row,y=35+row*29;
        if(i>=live.n)break;
        Entry *e=&live.v[i];
        bool active=chosenLive==e;
        roundrect(c,8,y,384,27,4,active?GOLD:0x29465B);
        roundrect(c,9+(active?1:0),y+1+(active?1:0),382-(active?2:0),25-(active?2:0),3,active?PARCH:PANEL);
        Color fg=active?INK:WHITE,sub=active?INK2:MUTED;
        FMT(b,"%s  %s",gameTitle(e->game),e->region);
        fit(c,F_BOLD,15,y+2,192,fg,b);
        if(e->state==P_FILE){
            sizeText(e->size,sz,sizeof sz);
            timeString(e->mtime,dt,sizeof dt,"%Y-%m-%d %H:%M");
            if(e->readable)FMT(b,"%s  |  %s  |  %s",e->valid?"FOUND":"CHECK",sz,dt);
            else FMT(b,"FOUND  |  unreadable or too large");
            fit(c,F_SMALL,15,y+16,320,sub,b);
        }else{
            text(c,F_SMALL,15,y+16,sub,e->state==P_MISSING?"Not found on SD card":"Cannot access this file");
        }
        if(canonIndex(e->path)<0){
            FMT(b,"%s",e->card);
            FMT(b,"%s  |  %s",e->card,baseName(e->path));
            fit(c,F_SMALL,210,y+4,127,sub,b);
        }
        roundrect(c,343,y+5,42,17,3,active?INK:BG);
        center(c,F_BODY,364,y+8,GOLD,e->id);
    }

    Entry *detail=modal==MODAL_RESTORE?&plan.backup:modal==MODAL_DELETE?&deleteEntry:chosen;
    roundrect(c,8,152,384,30,4,PARCH2);
    if(detail){
        const char *r=idRegion(detail->id);
        if(*r)FMT(b,"Header %s: %s %s",detail->id,gameTitle(idGame(detail->id)),r);
        else if(detail->state==P_FILE)FMT(b,"Header %s: unrecognized or damaged save",detail->id);
        else FMT(b,"No save header available");
        fit(c,F_BODY,15,155,275,INK,b);
        if(detail->readable){
            FMT(b,"CRC32 %08X",(unsigned)detail->crc);
            right(c,F_SMALL,385,156,INK2,b);
        }
        if(tab==TAB_BACK||modal!=MODAL_NONE){
            if(detail->corrupt)FMT(b,"CHECKSUM ERROR - this backup cannot be restored");
            else if(detail->target[0]){char db[PL];FMT(b,"Restores to: %s",restoreDest(detail,db)+5);}
            else FMT(b,"Restore destination unknown");
        }else FMT(b,"%s",detail->path+5);
        fit(c,F_SMALL,15,169,370,detail->corrupt?RED:INK2,b);
    }else text(c,F_BODY,15,161,INK,"Select a save to view its Game ID.");

    text(c,F_SMALL,10,187,GOLD,"RECENT ACTIVITY");
    if(live.n>4){
        FMT(b,"Live saves %d-%d of %d",topOffset+1,clampi(topOffset+4,0,live.n),live.n);
        right(c,F_SMALL,390,187,MUTED,b);
    }
    for(int i=0;i<3&&i<logCount;i++){
        Color col=logs[i].kind==2?CORAL:logs[i].kind==1?0xB9DDB0:MUTED;
        fit(c,F_SMALL,10,200+i*12,380,col,logs[i].msg);
    }
}

static bool enabled(int id){
    Entry *e=selected();
    switch(id){
    case B_ALL:return foundCount()>0;
    case B_SELECTED:{
        Entry *l=tab==TAB_LIVE?e:liveFor(e);
        return l&&l->state==P_FILE&&l->readable;
    }
    case B_RESTORE:
        if(recoveryBlocked||!e)return false;
        if(tab==TAB_BACK)return e->readable&&e->valid&&e->metaOk&&!e->corrupt&&e->target[0];
        for(int i=0;i<backups.n;i++)if(eqi(backups.v[i].target,e->path))return true;
        return false;
    case B_DELETE:return tab==TAB_BACK&&e&&!recoveryBlocked;
    case B_PREV:return page[tab]>0;
    case B_NEXT:return (page[tab]+1)*4<currentList()->n;
    default:
        if(id>=B_ROW&&id<B_ROW+4)return page[tab]*4+id-B_ROW<currentList()->n;
        return id!=B_NONE;
    }
}
static void button(Canvas *c,const Button *bt,const char *label,int style){
    bool on=enabled(bt->id);
    Color fill=PANEL2,fg=WHITE,edge=BORDER;
    if(style==1){fill=GOLD;fg=INK;edge=0xF2D99F;}
    if(style==2){fill=PARCH;fg=INK;edge=0xC9AE7B;}
    if(style==3){fill=0x542F30;fg=0xFFE2D4;edge=0xA76552;}
    if(!on){fill=0x102A40;fg=0x8794A0;edge=0x294052;}
    if(on&&pressed==bt->id){fill=mix(fill,WHITE,65);}
    roundrect(c,bt->x,bt->y,bt->w,bt->h,5,edge);
    roundrect(c,bt->x+1,bt->y+1,bt->w-2,bt->h-2,4,fill);
    center(c,F_BOLD,bt->x+bt->w/2,bt->y+(bt->h-10)/2,fg,label);
}

static void drawBottom(void){
    Canvas *c=&bottom;char b[200],sz[32],dt[40];
    background(c);
    if(modal!=MODAL_NONE){
        roundrect(c,5,5,310,230,7,GOLD);
        roundrect(c,7,7,306,226,6,PARCH);
        Entry *e=modal==MODAL_RESTORE?&plan.backup:&deleteEntry;
        center(c,F_MED,160,15,modal==MODAL_RESTORE?INK:RED,modal==MODAL_RESTORE?"Restore this save?":"Delete this backup?");
        FMT(b,"%s  %s",gameTitle(e->game),e->region);
        center(c,F_BOLD,160,42,INK,b);
        stampText(e->stamp,dt,sizeof dt,true);sizeText(e->size,sz,sizeof sz);
        FMT(b,"%s   |   %s",dt,sz);center(c,F_BODY,160,60,INK2,b);
        if(modal==MODAL_RESTORE){
            FMT(b,"Game ID %s   |   %s",e->id,e->card[0]?e->card:"Card A");
            center(c,F_BODY,160,77,INK,b);
            {char db[PL];fit(c,F_SMALL,15,95,290,INK2,restoreDest(e,db)+5);}
            center(c,F_BODY,160,113,GREEN,plan.liveState==P_FILE?"Current save will be backed up first.":"No current save exists; one will be created.");
            center(c,F_BODY,160,130,INK,holdMs?"Keep holding A + X...":"Or hold A + X for 1 second");
            if(holdMs){
                roundrect(c,16,143,288,4,2,PARCH2);
                roundrect(c,16,143,(int)(288*(holdMs>1000?1000:holdMs)/1000),4,2,GREEN);
            }
        }else{
            FMT(b,"Game ID %s%s",e->id,e->safety?"   |   Pre-restore safety copy":"");
            center(c,F_BODY,160,80,INK,b);
            center(c,F_BODY,160,105,INK2,"This permanently deletes the backup.");
            center(c,F_BODY,160,123,INK2,"Your live game save will not change.");
        }
        button(c,&modalButtons[0],modal==MODAL_RESTORE?"CONFIRM RESTORE":"CONFIRM DELETE",modal==MODAL_RESTORE?1:3);
        button(c,&modalButtons[1],"CANCEL",2);
        return;
    }

    for(int t=0;t<2;t++){
        const Button *bt=&mainButtons[t];
        bool active=tab==t;
        roundrect(c,bt->x,bt->y,bt->w,bt->h,5,active?GOLD:PANEL2);
        FMT(b,"%s (%d)",t==0?"LIVE SAVES":"BACKUPS",t==0?foundCount():backups.n);
        center(c,F_BOLD,bt->x+bt->w/2,bt->y+7,active?INK:MUTED,b);
    }
    List *l=currentList();
    for(int row=0;row<4;row++){
        int i=page[tab]*4+row;
        const Button *bt=&mainButtons[2+row];
        if(i>=l->n)continue;
        Entry *e=&l->v[i];bool active=sel[tab]==i;
        roundrect(c,bt->x,bt->y,bt->w,bt->h,4,active?GOLD:0x29465B);
        roundrect(c,bt->x+1,bt->y+1,bt->w-2,bt->h-2,3,active?PARCH:PANEL);
        Color fg=active?INK:WHITE,sub=active?INK2:MUTED;
        sizeText(e->size,sz,sizeof sz);
        if(tab==TAB_LIVE){
            FMT(b,"%s %s",gameTitle(e->game),e->region);
            fit(c,F_BOLD,13,bt->y+7,145,fg,b);
            if(e->state==P_FILE){
                if(canonIndex(e->path)<0)FMT(b,"%s  %s",e->card,sz);
                else FMT(b,"%s",sz);
            }else FMT(b,"%s",e->state==P_MISSING?"Missing":"Error");
            right(c,F_BODY,259,bt->y+7,sub,b);
            idBadge(c,266,bt->y+4,41,e);
        }else{
            const char *shortGame=!strcmp(e->game,"WindWaker")?"Wind Waker":!strcmp(e->game,"TwilightPrincess")?"Twilight Princess":"Unknown";
            FMT(b,"%s %s",shortGame,e->region);
            fit(c,F_BODY,12,bt->y+2,205,fg,b);
            right(c,F_SMALL,307,bt->y+3,sub,sz);
            stampText(e->stamp,dt,sizeof dt,true);
            text(c,F_SMALL,12,bt->y+14,sub,dt);
            const char *tag=e->corrupt?"CHECKSUM ERROR":!e->valid?"INVALID":!e->metaOk?"META ERROR":e->safety?"SAFETY COPY":e->id;
            right(c,F_SMALL,307,bt->y+14,(e->corrupt||!e->valid||!e->metaOk)?(active?RED:CORAL):sub,tag);
        }
    }
    if(!l->n){
        roundrect(c,6,34,308,106,5,PARCH);
        center(c,F_BOLD,160,65,INK,"Your vault is empty");
        center(c,F_BODY,160,87,INK2,"Back up a live save to see it here.");
        center(c,F_BODY,160,105,INK2,"Backups are stored on your SD card.");
    }
    button(c,&mainButtons[6],"BACKUP ALL",1);
    button(c,&mainButtons[7],"BACKUP SELECTED",2);
    button(c,&mainButtons[8],"RESTORE SELECTED",2);
    button(c,&mainButtons[9],"DELETE BACKUP",3);
    button(c,&mainButtons[10],"<",0);
    button(c,&mainButtons[11],">",0);
    button(c,&mainButtons[12],"RESCAN",0);
    button(c,&mainButtons[13],"EXIT (START)",0);
}
static void render(void){drawTop();drawBottom();}

static int hitButton(int x,int y){
    const Button *bs=modal?modalButtons:mainButtons;
    int n=modal?2:(int)(sizeof mainButtons/sizeof mainButtons[0]);
    for(int i=0;i<n;i++)
        if(x>=bs[i].x&&x<bs[i].x+bs[i].w&&y>=bs[i].y&&y<bs[i].y+bs[i].h)
            return enabled(bs[i].id)?bs[i].id:0;
    return 0;
}

static void (*busyHook)(void)=NULL;
static void beginBusy(void){if(busyHook)busyHook();}
static void (*endHook)(void)=NULL;
static void endBusy(void){if(endHook)endHook();}

static void doBackup(bool all){
    char target[PL]="";
    Entry *e=selected();
    if(e)strcpy(target,e->target);
    beginBusy();
    refresh();
    int okCount=0,failCount=0;
    uint32_t lastCrc=0;size_t lastSize=0;
    for(int i=0;i<live.n;i++){
        Entry *l=&live.v[i];
        if(!all&&strcmp(l->path,target))continue;
        if(l->state!=P_FILE)continue;
        char out[PL];
        if(backupPath(l->path,out)){
            okCount++;
            Blob b;
            if(readBlob(out,&b)){lastCrc=b.crc;lastSize=b.size;freeBlob(&b);}
        }else{
            failCount++;
            logmsg(2,"%s %s: %s",gameTitle(l->game),l->region,err);
        }
    }
    if(okCount&&!failCount){
        if(all)logmsg(1,"Backed up %d save%s. All checksums verified.",okCount,okCount==1?"":"s");
        else logmsg(1,"Backup verified: %u bytes, CRC32 %08X.",(unsigned)lastSize,(unsigned)lastCrc);
    }else if(okCount&&failCount)logmsg(2,"%d backed up; %d failed. Live saves unchanged.",okCount,failCount);
    else if(!failCount)logmsg(2,"No live save found to back up.");
    refresh();
    if(okCount){sel[1]=0;syncScroll();}
    endBusy();
}

static void openRestore(void){
    Entry *e=selected();if(!e)return;
    if(tab==TAB_LIVE){
        for(int i=0;i<backups.n;i++){
            if(backupMatchesLive(&backups.v[i],e)){
                tab=TAB_BACK;sel[1]=i;syncScroll();
                logmsg(0,"Choose a backup, then tap RESTORE SELECTED.");
                return;
            }
        }
        logmsg(2,"No backups for this save.");return;
    }
    if(prepareRestore(e,&plan)){
        modal=MODAL_RESTORE;holdMs=0;holdArmed=false;pressed=0;
    }else logmsg(2,"%s",err);
}

static void confirmModal(void){
    if(modal==MODAL_RESTORE){
        beginBusy();
        bool ok=commitRestore(&plan);
        if(ok)logmsg(1,"Restore verified: %u bytes, CRC32 %08X.",(unsigned)plan.data.size,(unsigned)plan.data.crc);
        else logmsg(2,"%s",err);
        closeModal();refresh();endBusy();
    }else if(modal==MODAL_DELETE){
        beginBusy();
        if(deleteBackup(&deleteEntry))logmsg(1,"Backup deleted. Live save unchanged.");
        else logmsg(2,"%s",err);
        closeModal();refresh();endBusy();
    }
}

static void action(int id){
    if(!id)return;
    if(modal){
        if(id==B_CANCEL){closeModal();logmsg(0,"Cancelled. No changes made.");}
        else if(id==B_CONFIRM)confirmModal();
        return;
    }
    if(!enabled(id))return;
    if(id>=B_ROW&&id<B_ROW+4){
        sel[tab]=page[tab]*4+id-B_ROW;syncScroll();return;
    }
    switch(id){
    case B_LIVE:tab=TAB_LIVE;break;
    case B_BACK:tab=TAB_BACK;break;
    case B_ALL:doBackup(true);break;
    case B_SELECTED:doBackup(false);break;
    case B_RESTORE:openRestore();break;
    case B_DELETE:
        if(selected()){deleteEntry=*selected();modal=MODAL_DELETE;holdMs=0;holdArmed=false;pressed=0;}
        break;
    case B_EXIT:quit=true;break;
    case B_RESCAN:refresh();logmsg(0,"SD card scanned: %d live saves, %d backups.",foundCount(),backups.n);break;
    case B_PREV:sel[tab]=(page[tab]-1)*4;break;
    case B_NEXT:sel[tab]=(page[tab]+1)*4;break;
    }
    syncScroll();
}

__attribute__((unused)) static void moveSelection(int delta){
    if(modal)return;
    List *l=currentList();if(!l->n)return;
    sel[tab]=clampi(sel[tab]+delta,0,l->n-1);syncScroll();
}
static void updateHold(bool both,bool any,uint64_t elapsed){
    if(modal!=MODAL_RESTORE)return;
    if(!any){holdArmed=true;holdMs=0;return;}
    if(!holdArmed)return;
    if(both){
        holdMs+=elapsed;
        if(holdMs>=1000)confirmModal();
    }else holdMs=0;
}
