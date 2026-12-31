#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <errno.h>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef __3DS__
#include <3ds.h>
#endif

#define PL 768
#define MAX_SAVE (8u*1024u*1024u)
#define VAULT "/3ds/ZeldaSaveVault"
#define JOURNAL VAULT "/restore.journal"

#ifdef __3DS__
static const char *sdRoot="sdmc:";
#else
static char sdRoot[512]="";
#endif

static char err[180];
static bool fail(const char *f,...){
    va_list ap;va_start(ap,f);vsnprintf(err,sizeof err,f,ap);va_end(ap);return false;
}
static void fmt(char *out,size_t n,const char *f,...){
    va_list ap;va_start(ap,f);vsnprintf(out,n,f,ap);va_end(ap);
}
#define FMT(buf,...) fmt(buf,sizeof(buf),__VA_ARGS__)
static bool join(char *out,size_t n,const char *a,const char *b){
    size_t x=strlen(a),y=strlen(b);
    if(x+y+1>n)return fail("File path is too long.");
    memcpy(out,a,x);memcpy(out+x,b,y+1);return true;
}
static bool copystr(char *out,size_t n,const char *s){return join(out,n,s,"");}

typedef struct { char path[PL+512]; } Full;
static const char *fp(Full *f,const char *rel){
    if(!join(f->path,sizeof f->path,sdRoot,rel))f->path[0]=0;
    return f->path;
}
#define FP(rel) fp(&(Full){{0}},(rel))

#ifdef VAULT_TEST
static int faultRename=0,faultWrite=0,corruptWrite=0;
static int testRename(const char *a,const char *b);
#define RENAME testRename
#else
#define RENAME rename
#endif

enum { P_ERROR=-1,P_MISSING=0,P_FILE=1,P_DIR=2 };
static int probe(const char *rel,struct stat *out){
    struct stat st;
#ifdef __3DS__
    int r=stat(FP(rel),&st);
#else
    int r=lstat(FP(rel),&st);
#endif
    if(r){
        if(errno==ENOENT)return P_MISSING;
        return P_ERROR;
    }
    if(out)*out=st;
    if(S_ISREG(st.st_mode))return P_FILE;
    if(S_ISDIR(st.st_mode))return P_DIR;
    return P_ERROR;
}
static int exists(const char *rel){return probe(rel,NULL);}
static bool removeRel(const char *rel){return remove(FP(rel))==0;}
static bool moveRel(const char *a,const char *b){
    if(exists(b)!=P_MISSING)return fail("Destination already exists or is inaccessible.");
    Full x,y;
    if(RENAME(fp(&x,a),fp(&y,b))!=0)return fail("Could not rename file: %s",strerror(errno));
    return true;
}

typedef struct { uint8_t *data;size_t size;uint32_t crc; } Blob;
static void freeBlob(Blob *b){free(b->data);memset(b,0,sizeof *b);}
static uint32_t crc32buf(const uint8_t *p,size_t n){
    uint32_t c=0xFFFFFFFFu;
    for(size_t i=0;i<n;i++){
        c^=p[i];
        for(int k=0;k<8;k++)c=(c>>1)^(0xEDB88320u & (0u-(c&1u)));
    }
    return ~c;
}
static bool sameBlob(const Blob *a,const Blob *b){
    return a->size==b->size&&a->crc==b->crc&&(!a->size||!memcmp(a->data,b->data,a->size));
}
static bool readBlob(const char *rel,Blob *b){
    memset(b,0,sizeof *b);
    struct stat st;int p=probe(rel,&st);
    if(p!=P_FILE)return fail(p==P_MISSING?"File not found.":"Cannot read file.");
    if(st.st_size<0||(uint64_t)st.st_size>MAX_SAVE)return fail("File is too large to be a supported save.");
    FILE *f=fopen(FP(rel),"rb");
    if(!f)return fail("Cannot open file: %s",strerror(errno));
    size_t n=(size_t)st.st_size;
    b->data=malloc(n?n:1);
    if(!b->data){fclose(f);return fail("Not enough memory.");}
    bool ok=fread(b->data,1,n,f)==n;
    int extra=fgetc(f);
    if(extra!=EOF||ferror(f))ok=false;
    if(fclose(f))ok=false;
    if(!ok){freeBlob(b);return fail("File read failed or file changed while reading.");}
    b->size=n;b->crc=crc32buf(b->data,n);return true;
}
static bool verifyBlob(const char *rel,const Blob *b){
    Blob d;
    if(!readBlob(rel,&d))return false;
    bool ok=sameBlob(b,&d);
    freeBlob(&d);
    if(!ok)return fail("Verification failed: size, bytes or CRC32 differ.");
    return true;
}
static bool writeNew(const char *rel,const void *data,size_t n){
    if(exists(rel)!=P_MISSING)return fail("Refusing to overwrite an existing or inaccessible file.");
    int fd=open(FP(rel),O_WRONLY|O_CREAT|O_EXCL,0666);
    if(fd<0)return fail("Cannot create file: %s",strerror(errno));
    const uint8_t *p=data;size_t done=0;bool ok=true;
#ifdef VAULT_TEST
    if(faultWrite){
        faultWrite=0;
        if(n){ssize_t ignored=write(fd,p,n/2);(void)ignored;}
        ok=false;errno=ENOSPC;
    }
#endif
    while(ok&&done<n){
        ssize_t w=write(fd,p+done,n-done);
        if(w<0&&errno==EINTR)continue;
        if(w<=0){ok=false;break;}
        done+=(size_t)w;
    }
#ifdef VAULT_TEST
    if(ok&&corruptWrite&&n){
        corruptWrite=0;
        close(fd);
        FILE *f=fopen(FP(rel),"r+b");
        if(f){fputc(p[0]^0xFF,f);fclose(f);}
        fd=open(FP(rel),O_WRONLY);
    }
#endif
    int saved=errno;
    if(ok&&fsync(fd)!=0){ok=false;saved=errno;}
    if(fd>=0&&close(fd)!=0){ok=false;saved=errno;}
    if(!ok){removeRel(rel);return fail("Write failed: %s",strerror(saved?saved:EIO));}
    return true;
}
static bool writeVerified(const char *rel,const Blob *b){
    if(!writeNew(rel,b->data,b->size))return false;
    if(!verifyBlob(rel,b)){removeRel(rel);return false;}
    return true;
}

static time_t nowTime(void){
#ifdef __3DS__
    return (time_t)(osGetTime()/1000ULL-2208988800ULL);
#else
    return time(NULL);
#endif
}
static void timeString(time_t t,char *out,size_t n,const char *format){
    struct tm tm;
    if(!t){copystr(out,n,"Unknown");return;}
#ifdef __3DS__
    struct tm *r=gmtime(&t);if(r)tm=*r;
#else
    struct tm *r=localtime(&t);if(r)tm=*r;
#endif
    if(!r||!strftime(out,n,format,&tm))copystr(out,n,"Unknown");
}
static time_t modified(const char *rel){
#ifdef __3DS__
    u64 m=0;
    if(R_SUCCEEDED(archive_getmtime(FP(rel),&m))&&m)return (time_t)m;
    return 0;
#else
    struct stat st;return probe(rel,&st)==P_FILE?st.st_mtime:0;
#endif
}

typedef struct {
    char path[PL],target[PL];
    char game[20],region[32],id[5],card[8];
    char stamp[16];
    size_t size;
    uint32_t crc,seq;
    time_t mtime;
    int state;
    bool readable,valid,metaOk,safety,corrupt;
} Entry;
typedef struct { Entry *v;int n,cap; } List;
static List live,backups;
static uint32_t sequence;
static bool recoveryBlocked;

static Entry *addEntry(List *l){
    if(l->n==l->cap){
        int cap=l->cap?l->cap*2:16;
        Entry *v=realloc(l->v,(size_t)cap*sizeof *v);
        if(!v){fail("Not enough memory to list all files.");return NULL;}
        l->v=v;l->cap=cap;
    }
    Entry *e=&l->v[l->n++];memset(e,0,sizeof *e);return e;
}
static const char *baseName(const char *p){const char *s=strrchr(p,'/');return s?s+1:p;}
static bool eqi(const char *a,const char *b){
    while(*a&&*b){if(tolower((unsigned char)*a)!=tolower((unsigned char)*b))return false;a++;b++;}
    return *a==*b;
}
static bool starts(const char *s,const char *p){return strncmp(s,p,strlen(p))==0;}
static bool isGci(const char *s){size_t n=strlen(s);return n>4&&eqi(s+n-4,".gci");}
static bool isCard(const char *s){return eqi(s,"Card A")||eqi(s,"Card B");}
static const char *gameTitle(const char *g){
    if(!strcmp(g,"WindWaker"))return "Wind Waker";
    if(!strcmp(g,"TwilightPrincess"))return "Twilight Princess";
    return "Unknown game";
}
static const char *idGame(const char *id){
    if(!strncmp(id,"GZL",3))return "WindWaker";
    if(!strncmp(id,"GZ2",3))return "TwilightPrincess";
    return "";
}
static const char *idRegion(const char *id){
    if(!*idGame(id))return "";
    switch(id[3]){
        case 'E':return "USA";
        case 'P':return "EUR";
        case 'J':return "JPN";
        default:return "";
    }
}
static void headerId(const uint8_t *p,size_t n,char out[5]){
    if(n<4){strcpy(out,"????");return;}
    for(int i=0;i<4;i++)out[i]=(p[i]>=33&&p[i]<=126)?(char)p[i]:'?';
    out[4]=0;
}
static bool validGci(const uint8_t *h,size_t n,size_t total){
    if(n<64||total<64)return false;
    unsigned blocks=((unsigned)h[0x38]<<8)|h[0x39];
    if(!blocks||total!=64u+(size_t)blocks*8192u)return false;
    for(int i=0;i<4;i++)if(!isalnum(h[i]))return false;
    return true;
}

typedef struct { const char *game,*region,*file,*id; } Canon;
static const Canon canon[4]={
 {"WindWaker","USA","01-GZLE-gczelda.gci","GZLE"},
 {"WindWaker","EUR","01-GZLP-gczelda.gci","GZLP"},
 {"TwilightPrincess","USA","01-GZ2E-gczelda2.gci","GZ2E"},
 {"TwilightPrincess","EUR","01-GZ2P-gczelda2.gci","GZ2P"}
};
/* Twilight Princess 3D keeps its saves in /3ds/zeldatp/<region>/Card A/. */
static const char *gameFolder(int i){return i<2?"WindWaker":"zeldatp";}
static void canonPath(int i,char *out,size_t n){
    fmt(out,n,"/3ds/%s/%s/Card A/%s",gameFolder(i),canon[i].region,canon[i].file);
}
static int canonIndex(const char *path){
    for(int i=0;i<4;i++){char p[PL];canonPath(i,p,sizeof p);if(eqi(p,path))return i;}
    return -1;
}

/* Split a safe relative path into components. */
static int splitPath(const char *path,char parts[20][256]){
    if(path[0]!='/')return -1;
    int n=0;const char *p=path+1;
    while(*p){
        const char *e=strchr(p,'/');size_t len=e?(size_t)(e-p):strlen(p);
        if(!len||len>255||n>=20)return -1;
        memcpy(parts[n],p,len);parts[n][len]=0;
        if(!strcmp(parts[n],".")||!strcmp(parts[n],".."))return -1;
        for(size_t i=0;i<len;i++){
            unsigned char c=(unsigned char)parts[n][i];
            if(c<32||c==127||c=='\\'||c==':')return -1;
        }
        n++;
        if(!e)return n;
        p=e+1;
        if(!*p)return -1;
    }
    return -1;
}
static bool allowedTarget(const char *path){
    char (*parts)[256]=malloc(20*256);
    if(!parts)return false;
    int n=splitPath(path,parts);bool ok=false;
    if(n>=4&&!strcmp(parts[0],"3ds")&&(!strcmp(parts[1],"WindWaker")||!strcmp(parts[1],"TwilightPrincess")
       ||!strcmp(parts[1],"zeldatp")||!strcmp(parts[1],"DuskLight"))
       &&isCard(parts[n-2])&&isGci(parts[n-1])&&strlen(parts[n-1])<=247&&strlen(path)+8<PL)ok=true;
    free(parts);return ok;
}
static void describePath(Entry *e,const char *path){
    copystr(e->game,sizeof e->game,"Unknown");
    copystr(e->region,sizeof e->region,"");
    copystr(e->card,sizeof e->card,"");
    char (*parts)[256]=malloc(20*256);
    if(!parts)return;
    int n=splitPath(path,parts);
    if(n>=3){
        if(!strcmp(parts[1],"WindWaker"))
            copystr(e->game,sizeof e->game,parts[1]);
        else if(!strcmp(parts[1],"TwilightPrincess")||!strcmp(parts[1],"zeldatp")||!strcmp(parts[1],"DuskLight"))
            copystr(e->game,sizeof e->game,"TwilightPrincess");
        for(int i=2;i<n-1;i++){
            if(eqi(parts[i],"USA")||eqi(parts[i],"EUR")||eqi(parts[i],"JPN")||eqi(parts[i],"JAP")){
                const char *r=eqi(parts[i],"USA")?"USA":eqi(parts[i],"EUR")?"EUR":"JPN";
                copystr(e->region,sizeof e->region,r);break;
            }
        }
        if(!e->region[0]&&n>=4&&!isCard(parts[2])){
            size_t k=0;
            for(size_t i=0;parts[2][i]&&k<sizeof e->region-1;i++){
                unsigned char c=(unsigned char)parts[2][i];
                e->region[k++]=(isalnum(c)||c=='-')?(char)c:'-';
            }
            e->region[k]=0;
        }
        if(isCard(parts[n-2]))copystr(e->card,sizeof e->card,eqi(parts[n-2],"Card A")?"Card A":"Card B");
    }
    free(parts);
    if(!e->region[0])copystr(e->region,sizeof e->region,*idRegion(e->id)?idRegion(e->id):"Unknown");
}

static void inspect(Entry *e){
    struct stat st;e->state=probe(e->path,&st);
    strcpy(e->id,"----");
    e->size=0;e->crc=0;e->readable=false;e->valid=false;e->mtime=0;
    if(e->state!=P_FILE)return;
    e->size=st.st_size>0?(size_t)st.st_size:0;
    e->mtime=modified(e->path);
    Blob b;
    if(readBlob(e->path,&b)){
        e->readable=true;e->crc=b.crc;e->size=b.size;
        headerId(b.data,b.size,e->id);
        e->valid=validGci(b.data,b.size,b.size);
        freeBlob(&b);
    }else{
        FILE *f=fopen(FP(e->path),"rb");
        if(f){uint8_t h[4];size_t n=fread(h,1,4,f);headerId(h,n,e->id);fclose(f);}
    }
}

static int scanWarnings;
static void addLive(const char *path){
    for(int i=0;i<live.n;i++)if(eqi(live.v[i].path,path))return;
    if(!allowedTarget(path)){scanWarnings++;return;}
    Entry *e=addEntry(&live);if(!e){scanWarnings++;return;}
    copystr(e->path,sizeof e->path,path);copystr(e->target,sizeof e->target,path);
    inspect(e);describePath(e,path);
}
static void walk(const char *dir,int depth){
    if(depth>12){scanWarnings++;return;}
    DIR *d=opendir(FP(dir));
    if(!d){if(errno!=ENOENT)scanWarnings++;return;}
    struct dirent *de;
    for(;;){
        errno=0;de=readdir(d);
        if(!de){if(errno)scanWarnings++;break;}
        if(!strcmp(de->d_name,".")||!strcmp(de->d_name,".."))continue;
        char p[PL],tail[300];
        if(!join(tail,sizeof tail,"/",de->d_name)||!join(p,sizeof p,dir,tail)){scanWarnings++;continue;}
        int type=exists(p);
        if(type==P_DIR)walk(p,depth+1);
        else if(type==P_FILE&&isCard(baseName(dir))&&isGci(de->d_name))addLive(p);
        else if(type==P_ERROR&&isCard(baseName(dir))&&isGci(de->d_name))scanWarnings++;
    }
    closedir(d);
}

static bool ensureDir(const char *p){
    int s=exists(p);
    if(s==P_DIR)return true;
    if(s!=P_MISSING)return fail("Cannot use folder: %s",p);
    if(mkdir(FP(p),0777)&&errno!=EEXIST)return fail("Cannot create folder: %s",strerror(errno));
    if(exists(p)!=P_DIR)return fail("Cannot create folder: %s",p);
    return true;
}
static bool ensureVault(void){return ensureDir("/3ds")&&ensureDir(VAULT);}
static bool __attribute__((unused)) ensureParents(const char *path){
    char p[PL];if(!copystr(p,sizeof p,path))return false;
    for(size_t i=1;p[i];i++){
        if(p[i]=='/'){
            p[i]=0;
            bool ok=ensureDir(p);
            p[i]='/';
            if(!ok)return false;
        }
    }
    return true;
}
static bool checkParents(const char *path){
    char p[PL];if(!copystr(p,sizeof p,path))return false;
    for(size_t i=1;p[i];i++){
        if(p[i]=='/'){
            p[i]=0;int s=exists(p);p[i]='/';
            if(s!=P_DIR&&s!=P_MISSING)return fail("A destination folder is inaccessible.");
        }
    }
    return true;
}

static bool digits(const char *s,int n){
    for(int i=0;i<n;i++)if(!isdigit((unsigned char)s[i]))return false;
    return true;
}
static bool parseStamp(const char *name,char stamp[16],unsigned *suffix){
    size_t n=strlen(name);
    for(size_t i=0;i+15<=n;i++){
        const char *s=name+i;
        if(digits(s,8)&&s[8]=='_'&&digits(s+9,6)&&(i==0||name[i-1]=='_')){
            const char *end=s+15;unsigned suf=0;
            if(*end=='_'&&isdigit((unsigned char)end[1])){
                end++;
                while(isdigit((unsigned char)*end)){if(suf<100000)suf=suf*10+(unsigned)(*end-'0');end++;}
            }
            if(eqi(end,".gci")){memcpy(stamp,s,15);stamp[15]=0;*suffix=suf;return true;}
        }
    }
    return false;
}

/* Case-insensitive prefix test that ends on a '/' boundary. */
static bool startsFolder(const char *path,const char *prefix){
    size_t n=strlen(prefix);
    for(size_t i=0;i<n;i++)if(tolower((unsigned char)path[i])!=tolower((unsigned char)prefix[i]))return false;
    return true;
}
static bool parentDir(const char *path,char *out,size_t n){
    if(!copystr(out,n,path))return false;
    char *s=strrchr(out,'/');
    if(!s||s==out)return false;
    *s=0;return true;
}
static bool parentExists(const char *path){
    char p[PL];
    return parentDir(path,p,sizeof p)&&exists(p)==P_DIR;
}
/* Where a backup is restored.
   The recorded original path is used whenever its folder still exists, or the
   file itself is still there. A backup recorded under an older Twilight
   Princess folder (/3ds/TwilightPrincess or /3ds/DuskLight) whose folder is
   gone is restored to the same place under /3ds/zeldatp, but only if that
   folder exists. Otherwise the restore is refused: no folder is created and
   nothing is written anywhere else. */
static bool resolveDest(const char *target,char out[PL]){
    if(!allowedTarget(target))return fail("Cannot determine where this backup belongs.");
    if(exists(target)==P_FILE||parentExists(target))return copystr(out,PL,target);
    static const char *legacy[]={"/3ds/TwilightPrincess/","/3ds/DuskLight/saves/","/3ds/DuskLight/"};
    for(int i=0;i<3;i++){
        if(!startsFolder(target,legacy[i]))continue;
        char mapped[PL];
        fmt(mapped,sizeof mapped,"/3ds/zeldatp/%s",target+strlen(legacy[i]));
        if(allowedTarget(mapped)&&(exists(mapped)==P_FILE||parentExists(mapped)))return copystr(out,PL,mapped);
        break;
    }
    char p[PL];parentDir(target,p,sizeof p);
    return fail("The folder %s is not on the SD card; restore blocked so nothing goes to a new or wrong folder.",p);
}

static bool resolveDestQuiet(const char *target,char out[PL]){
    char saved[sizeof err];memcpy(saved,err,sizeof err);
    bool ok=resolveDest(target,out);
    memcpy(err,saved,sizeof err);
    return ok;
}

static bool inferTarget(Entry *e){
    const char *name=baseName(e->path);
    char game[20]="",region[32]="";
    if(starts(name,"WindWaker_"))strcpy(game,"WindWaker");
    else if(starts(name,"TwilightPrincess_"))strcpy(game,"TwilightPrincess");
    if(game[0]){
        const char *r=name+strlen(game)+1;
        const char *u=strchr(r,'_');
        if(u&&(size_t)(u-r)<sizeof region){memcpy(region,r,(size_t)(u-r));region[u-r]=0;}
    }else{
        copystr(game,sizeof game,idGame(e->id));
        copystr(region,sizeof region,idRegion(e->id));
    }
    for(int i=0;i<4;i++){
        if(!strcmp(game,canon[i].game)&&!strcmp(region,canon[i].region)){
            canonPath(i,e->target,sizeof e->target);
            if(exists(e->target)!=P_FILE){
                int hit=-1,count=0;
                for(int k=0;k<live.n;k++){
                    Entry *l=&live.v[k];
                    if(l->state!=P_FILE||strcmp(l->game,canon[i].game))continue;
                    if(strcmp(l->region,canon[i].region)&&strcmp(l->id,canon[i].id))continue;
                    hit=k;count++;
                }
                if(count==1)copystr(e->target,sizeof e->target,live.v[hit].path);
            }
            return true;
        }
    }
    copystr(e->game,sizeof e->game,game[0]?game:"Unknown");
    copystr(e->region,sizeof e->region,region[0]?region:"Unknown");
    return false;
}

typedef struct { size_t size;uint32_t crc,seq;char target[PL]; } Meta;
static bool readMeta(const char *backup,Meta *m,bool *present){
    char mp[PL];memset(m,0,sizeof *m);*present=false;
    if(!join(mp,sizeof mp,backup,".meta"))return false;
    int s=exists(mp);
    if(s==P_MISSING)return true;
    *present=true;
    Blob b;if(!readBlob(mp,&b))return false;
    char buf[1200];
    if(b.size>=sizeof buf){freeBlob(&b);return fail("Backup metadata is invalid.");}
    memcpy(buf,b.data,b.size);buf[b.size]=0;freeBlob(&b);
    char *line1=strtok(buf,"\n"),*line2=strtok(NULL,"\n"),*line3=strtok(NULL,"\n"),*extra=strtok(NULL,"\n");
    unsigned long long size=0;unsigned crc=0,seq=0;int used=0;
    if(!line1||strcmp(line1,"ZELDAVAULT1")||!line2||!line3||extra||!allowedTarget(line2)||
       sscanf(line3,"%llu %x %u %n",&size,&crc,&seq,&used)!=3||line3[used]||size>MAX_SAVE)
        return fail("Backup metadata is damaged; restore blocked.");
    copystr(m->target,sizeof m->target,line2);
    m->size=(size_t)size;m->crc=crc;m->seq=seq;return true;
}

static int folderRank(const char *path){
    if(starts(path,"/3ds/WindWaker/"))return 0;
    if(starts(path,"/3ds/zeldatp/"))return 1;
    return 2;
}
static int liveCompare(const void *aa,const void *bb){
    const Entry *a=aa,*b=bb;
    int x=canonIndex(a->path),y=canonIndex(b->path);
    if(x<0)x=4+folderRank(a->path);
    if(y<0)y=4+folderRank(b->path);
    if(x!=y)return x-y;
    return strcmp(a->path,b->path);
}
static int backupCompare(const void *aa,const void *bb){
    const Entry *a=aa,*b=bb;
    int c=strcmp(b->stamp,a->stamp);if(c)return c;
    if(a->seq!=b->seq)return a->seq>b->seq?-1:1;
    if(a->mtime!=b->mtime)return a->mtime>b->mtime?-1:1;
    unsigned x=0,y=0;char s[16];
    parseStamp(baseName(a->path),s,&x);parseStamp(baseName(b->path),s,&y);
    if(x!=y)return x>y?-1:1;
    return strcmp(b->path,a->path);
}
static void scanBackups(void){
    backups.n=0;
    DIR *d=opendir(FP(VAULT));
    if(!d){if(errno!=ENOENT)scanWarnings++;return;}
    struct dirent *de;
    for(;;){
        errno=0;de=readdir(d);
        if(!de){if(errno)scanWarnings++;break;}
        if(!isGci(de->d_name))continue;
        char p[PL],tail[300];
        if(!join(tail,sizeof tail,VAULT "/",de->d_name)||!copystr(p,sizeof p,tail)){scanWarnings++;continue;}
        if(exists(p)!=P_FILE)continue;
        Entry *e=addEntry(&backups);if(!e){scanWarnings++;break;}
        copystr(e->path,sizeof e->path,p);inspect(e);
        e->safety=starts(de->d_name,"pre_restore_");
        unsigned suffix=0;
        if(!parseStamp(de->d_name,e->stamp,&suffix)){
            if(e->mtime)timeString(e->mtime,e->stamp,sizeof e->stamp,"%Y%m%d_%H%M%S");
            else strcpy(e->stamp,"00000000_000000");
        }
        Meta m;bool present=false;
        bool ok=readMeta(p,&m,&present);
        e->metaOk=ok;
        if(ok&&present){
            copystr(e->target,sizeof e->target,m.target);
            e->seq=m.seq;
            if(m.seq>sequence)sequence=m.seq;
            e->corrupt=!e->readable||e->size!=m.size||e->crc!=m.crc;
        }else if(ok){
            inferTarget(e);
        }
        if(e->target[0])describePath(e,e->target);
        else if(!e->game[0]){
            copystr(e->game,sizeof e->game,*idGame(e->id)?idGame(e->id):"Unknown");
            copystr(e->region,sizeof e->region,*idRegion(e->id)?idRegion(e->id):"Unknown");
        }
    }
    closedir(d);
    if(backups.n>1)qsort(backups.v,(size_t)backups.n,sizeof(Entry),backupCompare);
}

/* Logging is shared by recovery and the UI. */
typedef struct { char msg[160];int kind; } LogLine;
static LogLine logs[8];static int logCount;
static void logmsg(int kind,const char *f,...){
    for(int i=7;i>0;i--)logs[i]=logs[i-1];
    va_list ap;va_start(ap,f);vsnprintf(logs[0].msg,sizeof logs[0].msg,f,ap);va_end(ap);
    logs[0].kind=kind;if(logCount<8)logCount++;
}

static bool uniqueBackup(const char *prefix,const char *stamp,char out[PL]){
    for(unsigned i=1;i<100000;i++){
        char p[PL],m[PL];int n;
        if(i==1)n=snprintf(p,sizeof p,VAULT "/%s_%s.gci",prefix,stamp);
        else n=snprintf(p,sizeof p,VAULT "/%s_%s_%u.gci",prefix,stamp,i);
        if(n<0||(size_t)n>=sizeof p)return fail("Backup name is too long.");
        if(!join(m,sizeof m,p,".meta"))return false;
        if(exists(p)==P_MISSING&&exists(m)==P_MISSING){strcpy(out,p);return true;}
    }
    return fail("Could not find an unused backup name.");
}
static bool storeBackup(const char *target,const Blob *b,bool safety,char out[PL]){
    if(!allowedTarget(target))return fail("Invalid save location.");
    if(!ensureVault())return false;
    Entry e;memset(&e,0,sizeof e);
    headerId(b->data,b->size,e.id);describePath(&e,target);
    char prefix[64],stamp[32],meta[PL],tmp[PL];
    if(safety)strcpy(prefix,"pre_restore");
    else FMT(prefix,"%s_%s",e.game,e.region);
    timeString(nowTime(),stamp,sizeof stamp,"%Y%m%d_%H%M%S");
    if(!digits(stamp,8)||stamp[8]!='_'||!digits(stamp+9,6))return fail("Console clock could not be read.");
    if(!uniqueBackup(prefix,stamp,out))return false;
    if(!join(meta,sizeof meta,out,".meta"))return false;

    /* Use a fixed staging name only if it is free; otherwise choose another. */
    bool found=false;
    for(int i=0;i<1000;i++){
        FMT(tmp,VAULT "/staging-%d.tmp",i);
        if(exists(tmp)==P_MISSING){found=true;break;}
    }
    if(!found)return fail("Too many unfinished backup files in the vault.");
    if(!writeVerified(tmp,b))return false;

    char textbuf[1200];
    uint32_t seq=sequence+1;
    FMT(textbuf,"ZELDAVAULT1\n%s\n%llu %08X %u\n",target,(unsigned long long)b->size,(unsigned)b->crc,(unsigned)seq);
    Blob mb={(uint8_t*)textbuf,strlen(textbuf),0};mb.crc=crc32buf(mb.data,mb.size);
    if(!writeVerified(meta,&mb)){removeRel(tmp);return false;}
    if(!moveRel(tmp,out)){removeRel(tmp);removeRel(meta);return false;}
    if(!verifyBlob(out,b))return false;
    sequence=seq;return true;
}
static bool backupPath(const char *path,char out[PL]){
    Blob b,again;
    if(!readBlob(path,&b))return false;
    bool ok=storeBackup(path,&b,false,out);
    if(ok){
        ok=readBlob(path,&again);
        if(ok){
            if(!sameBlob(&b,&again))ok=fail("Live save changed during backup. Close the game and try again.");
            freeBlob(&again);
        }
    }
    freeBlob(&b);return ok;
}

typedef struct {
    char target[PL];
    bool hadOld;
    size_t oldSize,newSize;
    uint32_t oldCrc,newCrc;
    char safety[PL];
} Journal;

static bool matches(const char *p,size_t size,uint32_t crc){
    Blob b;if(!readBlob(p,&b))return false;
    bool ok=b.size==size&&b.crc==crc;freeBlob(&b);return ok;
}
static bool removeIfExists(const char *p){
    int s=exists(p);
    if(s==P_MISSING)return true;
    if(s!=P_FILE)return fail("Cannot remove an inaccessible file.");
    if(!removeRel(p))return fail("Could not remove temporary file: %s",strerror(errno));
    return true;
}
static bool writeJournal(const Journal *j){
    char buf[2000];
    FMT(buf,"ZSVRESTORE1\n%s\n%d %llu %08X %llu %08X\n%s\n",j->target,j->hadOld?1:0,
        (unsigned long long)j->oldSize,(unsigned)j->oldCrc,(unsigned long long)j->newSize,(unsigned)j->newCrc,
        j->safety[0]?j->safety:"-");
    Blob b={(uint8_t*)buf,strlen(buf),0};b.crc=crc32buf(b.data,b.size);
    const char *tmp=VAULT "/restore-journal.tmp";
    if(!removeIfExists(tmp))return false;
    if(!writeVerified(tmp,&b))return false;
    if(!moveRel(tmp,JOURNAL)){removeRel(tmp);return false;}
    return true;
}
static bool readJournal(Journal *j){
    Blob b;memset(j,0,sizeof *j);
    if(!readBlob(JOURNAL,&b))return false;
    char buf[2000];
    if(b.size>=sizeof buf){freeBlob(&b);return fail("Restore journal is damaged.");}
    memcpy(buf,b.data,b.size);buf[b.size]=0;freeBlob(&b);
    char *a=strtok(buf,"\n"),*t=strtok(NULL,"\n"),*v=strtok(NULL,"\n"),*s=strtok(NULL,"\n"),*x=strtok(NULL,"\n");
    int had=0,used=0;unsigned long long os=0,ns=0;unsigned oc=0,nc=0;
    if(!a||strcmp(a,"ZSVRESTORE1")||!t||!v||!s||x||!allowedTarget(t)||
       sscanf(v,"%d %llu %x %llu %x %n",&had,&os,&oc,&ns,&nc,&used)!=5||v[used]||
       (had!=0&&had!=1)||os>MAX_SAVE||ns>MAX_SAVE)
        return fail("Restore journal is damaged. No files were changed.");
    if(strcmp(s,"-")){
        if(!starts(s,VAULT "/pre_restore_")||strchr(s+strlen(VAULT)+1,'/')||!isGci(s))
            return fail("Restore journal safety path is invalid.");
        copystr(j->safety,sizeof j->safety,s);
    }
    copystr(j->target,sizeof j->target,t);j->hadOld=had;
    j->oldSize=(size_t)os;j->newSize=(size_t)ns;j->oldCrc=oc;j->newCrc=nc;
    if(j->hadOld&&!j->safety[0])return fail("Restore journal has no safety copy.");
    return true;
}

/* Finish a fully verified restore, otherwise roll back to the previous save. */
static bool recoverRestore(bool rollbackOnly){
    int js=exists(JOURNAL);
    if(js==P_MISSING){recoveryBlocked=false;return true;}
    recoveryBlocked=true;
    Journal j;
    if(js!=P_FILE||!readJournal(&j))return false;
    char old[PL],fresh[PL];
    if(!join(old,sizeof old,j.target,".zsvold")||!join(fresh,sizeof fresh,j.target,".zsvnew"))return false;
    int ts=exists(j.target),os=exists(old);
    if(ts==P_ERROR||os==P_ERROR||ts==P_DIR||os==P_DIR)return fail("Cannot inspect interrupted restore.");
    bool completed=false;
    if(!rollbackOnly&&ts==P_FILE&&matches(j.target,j.newSize,j.newCrc)&&exists(fresh)==P_MISSING)
        completed=true;

    if(!completed){
        if(j.hadOld){
            if(ts==P_FILE&&matches(j.target,j.oldSize,j.oldCrc)&&os==P_MISSING){
                /* Original was never moved. */
            }else{
                const char *source=NULL;
                if(os==P_FILE&&matches(old,j.oldSize,j.oldCrc))source=old;
                else if(j.safety[0]&&matches(j.safety,j.oldSize,j.oldCrc))source=j.safety;
                if(!source)return fail("Interrupted restore: previous save could not be verified.");
                if(ts==P_FILE){
                    /* Preserve any unexpected current file before replacing it. */
                    Blob current;
                    if(!readBlob(j.target,&current))return false;
                    char saved[PL];
                    bool ok=storeBackup(j.target,&current,true,saved);
                    freeBlob(&current);
                    if(!ok)return false;
                    if(!removeRel(j.target))return fail("Could not roll back the interrupted restore.");
                }
                if(source==old){
                    if(!moveRel(old,j.target))return false;
                }else{
                    Blob previous;
                    if(!readBlob(source,&previous))return false;
                    bool ok=writeVerified(j.target,&previous);
                    freeBlob(&previous);
                    if(!ok)return false;
                }
                if(!matches(j.target,j.oldSize,j.oldCrc))return fail("Rollback verification failed.");
            }
        }else if(ts==P_FILE){
            Blob current;char saved[PL];
            if(!readBlob(j.target,&current))return false;
            bool ok=storeBackup(j.target,&current,true,saved);
            freeBlob(&current);
            if(!ok)return false;
            if(!removeRel(j.target))return fail("Could not roll back restore.");
        }
    }
    if(!removeIfExists(old)||!removeIfExists(fresh)||!removeIfExists(JOURNAL))return false;
    recoveryBlocked=false;
    logmsg(1,completed?"Finished an interrupted restore; checksum verified.":"Interrupted restore rolled back safely.");
    return true;
}

static void scanAll(void){
    scanWarnings=0;
    if(exists(JOURNAL)!=P_MISSING){
        if(!recoverRestore(false))logmsg(2,"%s",err);
    }else recoveryBlocked=false;
    live.n=0;
    for(int i=0;i<4;i++){char p[PL];canonPath(i,p,sizeof p);addLive(p);}
    walk("/3ds/WindWaker",0);
    walk("/3ds/zeldatp",0);
    walk("/3ds/TwilightPrincess",0);
    walk("/3ds/DuskLight",0);
    if(live.n>1)qsort(live.v,(size_t)live.n,sizeof(Entry),liveCompare);
    scanBackups();
}

static bool compatible(const Entry *e,const Blob *b){
    if(!e->metaOk)return fail("Backup metadata is damaged; restore blocked.");
    if(!e->target[0]||!allowedTarget(e->target))return fail("Cannot determine where this backup belongs.");
    char destPath[PL];
    if(!resolveDest(e->target,destPath))return false;
    if(!validGci(b->data,b->size,b->size))return fail("Backup is not a valid GCI save; restore blocked.");
    char id[5];headerId(b->data,b->size,id);
    Entry dest;memset(&dest,0,sizeof dest);
    strcpy(dest.id,"----");describePath(&dest,destPath);
    const char *g=idGame(id),*r=idRegion(id);
    if(*g&&strcmp(g,dest.game))return fail("Game ID %s belongs to a different game.",id);
    if(*r&&(!strcmp(dest.region,"USA")||!strcmp(dest.region,"EUR")||!strcmp(dest.region,"JPN"))&&strcmp(r,dest.region))
        return fail("Region mismatch: %s is %s; destination is %s.",id,r,dest.region);
    const char *name=baseName(destPath);
    if(strlen(name)>7&&name[2]=='-'){
        char fileid[5];memcpy(fileid,name+3,4);fileid[4]=0;
        if(*idGame(fileid)&&strcmp(fileid,id))return fail("Game ID %s does not match destination %s.",id,fileid);
    }
    int c=canonIndex(destPath);
    if(c>=0){
        if(strcmp(id,canon[c].id))return fail("Game ID %s does not match destination %s.",id,canon[c].id);
        const char *internal=c<2?"gczelda":"gczelda2";
        if(memcmp(b->data+4,"01",2)||strncmp((const char*)b->data+8,internal,32))
            return fail("Backup header does not match this Zelda save.");
    }
    return true;
}

typedef struct {
    Entry backup;
    Blob data;
    char dest[PL];   /* resolved restore destination */
    int liveState;
    size_t liveSize;
    uint32_t liveCrc;
} Plan;
static void clearPlan(Plan *p){freeBlob(&p->data);memset(p,0,sizeof *p);}

static bool checkBackup(const Entry *e,Blob *b){
    if(!starts(e->path,VAULT "/")||strchr(e->path+strlen(VAULT)+1,'/')||!isGci(e->path))
        return fail("Invalid backup location.");
    if(!readBlob(e->path,b))return false;
    if(!e->readable||b->size!=e->size||b->crc!=e->crc){
        freeBlob(b);return fail("Backup changed or is unreadable. Rescan and try again.");
    }
    Meta m;bool present;
    if(!readMeta(e->path,&m,&present)){freeBlob(b);return false;}
    if(present){
        if(m.size!=b->size||m.crc!=b->crc){freeBlob(b);return fail("Backup checksum failed; restore blocked.");}
        if(strcmp(m.target,e->target)){freeBlob(b);return fail("Backup destination changed. Rescan and try again.");}
    }else if(e->seq){
        freeBlob(b);return fail("Backup metadata is missing. Rescan and try again.");
    }
    return true;
}
static bool prepareRestore(const Entry *e,Plan *p){
    clearPlan(p);
    if(recoveryBlocked||exists(JOURNAL)!=P_MISSING)return fail("An interrupted restore needs recovery. Press SELECT to rescan.");
    if(!checkBackup(e,&p->data))return false;
    p->backup=*e;
    char dest[PL];
    if(!compatible(e,&p->data)||!resolveDest(e->target,dest)||!checkParents(dest)){clearPlan(p);return false;}
    copystr(p->dest,sizeof p->dest,dest);
    p->liveState=exists(dest);
    if(p->liveState==P_FILE){
        Blob cur;
        if(!readBlob(dest,&cur)){clearPlan(p);return false;}
        p->liveSize=cur.size;p->liveCrc=cur.crc;
        if(validGci(cur.data,cur.size,cur.size)&&memcmp(cur.data,p->data.data,4)){
            freeBlob(&cur);clearPlan(p);
            return fail("Current save has a different Game ID; restore blocked.");
        }
        freeBlob(&cur);
    }else if(p->liveState!=P_MISSING){
        clearPlan(p);return fail("Current save is inaccessible; restore blocked.");
    }
    return true;
}

static bool preservePending(const char *target,const char *suffix){
    char p[PL],out[PL];
    if(!join(p,sizeof p,target,suffix))return false;
    int s=exists(p);
    if(s==P_MISSING)return true;
    if(s!=P_FILE)return fail("Cannot inspect a pending game save.");
    Blob b;if(!readBlob(p,&b))return false;
    bool ok=storeBackup(target,&b,true,out);
    freeBlob(&b);return ok;
}

static bool commitRestore(Plan *p){
    if(recoveryBlocked||exists(JOURNAL)!=P_MISSING)return fail("An interrupted restore needs recovery.");
    if(!p->data.data)return fail("No restore has been selected.");
    Blob check;
    if(!checkBackup(&p->backup,&check))return false;
    bool same=sameBlob(&check,&p->data);freeBlob(&check);
    if(!same)return fail("Backup changed after confirmation was opened.");
    char dest[PL];
    if(!compatible(&p->backup,&p->data)||!resolveDest(p->backup.target,dest)||!checkParents(dest))return false;
    if(strcmp(dest,p->dest))return fail("Restore destination changed. Start the restore again.");

    const char *target=dest;
    char old[PL],fresh[PL];
    if(!join(old,sizeof old,target,".zsvold")||!join(fresh,sizeof fresh,target,".zsvnew"))return false;
    if(exists(old)!=P_MISSING||exists(fresh)!=P_MISSING)
        return fail("Leftover restore files found beside this save. Nothing changed.");

    Journal j;memset(&j,0,sizeof j);
    copystr(j.target,sizeof j.target,target);
    j.newSize=p->data.size;j.newCrc=p->data.crc;
    Blob current={0};
    int state=exists(target);
    if(state!=p->liveState)return fail("Live save changed. Start the restore again.");
    if(state==P_FILE){
        if(!readBlob(target,&current))return false;
        if(current.size!=p->liveSize||current.crc!=p->liveCrc){
            freeBlob(&current);return fail("Live save changed. Start the restore again.");
        }
        j.hadOld=true;j.oldSize=current.size;j.oldCrc=current.crc;
        if(!storeBackup(target,&current,true,j.safety)){freeBlob(&current);return false;}
        logmsg(1,"Safety copy saved: %s",baseName(j.safety));
    }else if(state==P_MISSING){
        /* The game can load a pending .new file when the main save is absent. */
        if(!preservePending(target,".new")||!preservePending(target,".old"))return false;
    }else return fail("Current save is inaccessible.");

    if(!parentExists(target)){freeBlob(&current);return fail("The destination folder is not on the SD card; restore blocked.");}
    if(!writeVerified(fresh,&p->data)){freeBlob(&current);return false;}

    bool unchanged=j.hadOld?verifyBlob(target,&current):exists(target)==P_MISSING;
    if(unchanged&&j.hadOld)unchanged=verifyBlob(j.safety,&current);
    freeBlob(&current);
    if(!unchanged){removeRel(fresh);return fail("Save changed before restore. Nothing was replaced.");}
    if(!writeJournal(&j)){
        if(exists(JOURNAL)==P_MISSING)removeRel(fresh);
        else recoveryBlocked=true;
        return false;
    }

    bool ok=true;
    if(j.hadOld)ok=moveRel(target,old);
    if(ok)ok=moveRel(fresh,target);
    if(ok)ok=verifyBlob(target,&p->data);
    if(!ok){
        char original[180];copystr(original,sizeof original,err);
        if(recoverRestore(true))return fail("%s Previous state restored.",original);
        return fail("Restore interrupted. Safety files kept; rescan to recover.");
    }
    /* The new save is verified. Leftover cleanup is retried on the next scan. */
    if(!removeIfExists(old)||!removeIfExists(JOURNAL)){
        recoveryBlocked=true;
        logmsg(2,"Restored and verified; cleanup will retry on rescan.");
    }
    return true;
}

static bool deleteBackup(const Entry *e){
    if(recoveryBlocked||exists(JOURNAL)!=P_MISSING)return fail("Rescan to recover the interrupted restore first.");
    if(!starts(e->path,VAULT "/")||strchr(e->path+strlen(VAULT)+1,'/')||!isGci(e->path))
        return fail("Only backups inside the vault can be deleted.");
    int s=exists(e->path);
    if(s!=P_FILE)return fail("Backup is missing or inaccessible.");
    if(e->readable){
        Blob b;if(!readBlob(e->path,&b))return false;
        bool ok=b.size==e->size&&b.crc==e->crc;freeBlob(&b);
        if(!ok)return fail("Backup changed. Rescan before deleting.");
    }
    if(!removeRel(e->path))return fail("Could not delete backup: %s",strerror(errno));
    char meta[PL];
    if(join(meta,sizeof meta,e->path,".meta")&&exists(meta)==P_FILE)removeRel(meta);
    return true;
}
