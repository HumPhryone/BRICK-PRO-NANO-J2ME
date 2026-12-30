/* FreeJ2ME-Plus v0.5.1 RMS -> nano_j2me NJRS v1. Read-only source;
 * stage all stores before touching the destination, apply on next launch.
 * Included by the BRICK port, also exercised by a standalone host test. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <sys/stat.h>
#include <time.h>
#if !defined(_WIN32)
#include <dirent.h>
#include <unistd.h>
#include <strings.h>

#define BI_PATH 2200
#define BI_NAME 256
#define BI_MAX_STORES 256
#define BI_MAX_RECORD (1024u * 1024u)
#define BI_MAX_TOTAL (64u * 1024u * 1024u)
#define BI_MAX_META (2u * 1024u * 1024u)
#define BI_PENDING ".legacy-rms-pending"
#define BI_TEMP ".legacy-rms-staging"

/* Only a regular file/directory, never a symlink. */
static int bi_kind(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (S_ISREG(st.st_mode)) return 1;
    if (S_ISDIR(st.st_mode)) return 2;
    return -1;
}
static int bi_join(char *out, size_t cap, const char *a, const char *b)
{
    int n = snprintf(out, cap, "%s/%s", a, b);
    return n > 0 && (size_t)n < cap;
}
static int bi_leaf(const char *s)
{
    return *s && strcmp(s, ".") && strcmp(s, "..") &&
        !strchr(s, '/') && !strchr(s, '\\') && !strchr(s, ':');
}
static int bi_rms_name(const char *s)
{
    size_t n = strlen(s);
    return n > 4 && !strcasecmp(s+n-4, ".rms");
}
typedef struct {
    char owner[BI_NAME], vendor[BI_NAME], version[BI_NAME];
    char name[BI_NAME], base[BI_NAME];
    uint16_t *ids;
    unsigned count, next;
    uint64_t modified;
    unsigned seen;
} bi_meta;
typedef struct {
    char source[BI_PATH], target[BI_NAME];
    int old_binary;
} bi_item;
typedef struct {
    bi_item item[BI_MAX_STORES];
    unsigned count, conflicts;
    int version_mismatch;
    int alternate_name, legacy_binary, encoding_recovered;
    char source_version[BI_NAME];
} bi_plan;

static void bi_meta_free(bi_meta *m) { free(m->ids); m->ids = NULL; }
static const char *bi_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}
/* FreeJ2ME emits each value on its own line, enclosed in quotes, with no
 * escaping of embedded backslashes. Read the writer's actual representation
 * (do not interpret record names such as A\\B as JSON escape sequences). */
static int bi_string(const char *p, char *out, size_t cap)
{
    const char *e; size_t n;
    p = bi_ws(p);
    if (*p++ != '"') return 0;
    e = strrchr(p, '"');
    if (!e || (*bi_ws(e+1) && *bi_ws(e+1) != ',')) return 0;
    n = (size_t)(e-p);
    if (n >= cap) return 0;
    memcpy(out,p,n); out[n] = 0; return 1;
}
static int bi_number(const char *p, uint64_t *v, const char **end)
{
    uint64_t x=0; unsigned digit;
    p=bi_ws(p);
    if (*p<'0'||*p>'9') return 0;
    do {
        digit=(unsigned)(*p++-'0');
        if (x>(UINT64_MAX-digit)/10) return 0;
        x=x*10+digit;
    } while (*p>='0'&&*p<='9');
    *v=x; *end=bi_ws(p); return 1;
}
static int bi_ids(const char *p, bi_meta *m)
{
    uint8_t *seen=calloc(65536u,1); uint64_t v; int ok=0;
    if (!seen) return 0;
    m->ids=malloc(65535u*sizeof(*m->ids)); if (!m->ids) goto done;
    p=bi_ws(p); if (*p++!='[') goto done;
    p=bi_ws(p);
    if (*p!=']') for (;;) {
        if (!bi_number(p,&v,&p)||!v||v>=65535u||seen[v]||m->count>=4096u) goto done;
        seen[v]=1; m->ids[m->count++]=(uint16_t)v;
        if (*p==']') break;
        if (*p++!=',') goto done;
    }
    p=bi_ws(p+1); ok=(!*p||*p==',');
done: free(seen); return ok;
}
enum { BI_OWNER=1, BI_VENDOR=2, BI_VERSION=4, BI_STORE=8, BI_BASE=16,
       BI_IDS=32, BI_NEXT=64, BI_MOD=128, BI_ALL=255 };
static int bi_meta_read(const char *path, bi_meta *m)
{
    FILE *f=NULL; char *buf=NULL,*line,*e; long size; int ok=0; unsigned i;
    memset(m,0,sizeof(*m));
    if (bi_kind(path)!=1 || !(f=fopen(path,"rb"))) goto done;
    if (fseek(f,0,SEEK_END)|| (size=ftell(f))<=0 || size>BI_MAX_META ||
        fseek(f,0,SEEK_SET)) goto done;
    buf=malloc((size_t)size+1); if(!buf || fread(buf,1,(size_t)size,f)!=(size_t)size) goto done;
    if(memchr(buf,0,(size_t)size)) goto done;
    buf[size]=0;
    line=buf;
    if(size>=3&&(unsigned char)buf[0]==0xef&&(unsigned char)buf[1]==0xbb&&(unsigned char)buf[2]==0xbf)line+=3;
    if (*bi_ws(line)!='{') goto done;
    {char *tail=buf+size;while(tail>buf&&(tail[-1]==' '||tail[-1]=='\n'||tail[-1]=='\r'||tail[-1]=='\t'))--tail;
     if(tail==buf||tail[-1]!='}')goto done;}
    for(;line;line=e) {
        const char *p,*val,*end; unsigned bit=0; char key[48],*dst=NULL; uint64_t x;
        size_t n; e=strchr(line,'\n'); if(e)*e++=0;
        p=bi_ws(line); if(*p!='"')continue;
        val=strchr(++p,'"'); if(!val)goto done;
        n=(size_t)(val-p); if(n>=sizeof key)continue;
        memcpy(key,p,n);key[n]=0;val=bi_ws(val+1);if(*val++!=':')goto done;
        if(!strcmp(key,"ownerName")){bit=BI_OWNER;dst=m->owner;}
        else if(!strcmp(key,"ownerVendor")){bit=BI_VENDOR;dst=m->vendor;}
        else if(!strcmp(key,"ownerVersion")){bit=BI_VERSION;dst=m->version;}
        else if(!strcmp(key,"recordName")){bit=BI_STORE;dst=m->name;}
        else if(!strcmp(key,"baseName")){bit=BI_BASE;dst=m->base;}
        else if(!strcmp(key,"ids"))bit=BI_IDS;
        else if(!strcmp(key,"compatibleLastId"))bit=BI_NEXT;
        else if(!strcmp(key,"lastModified"))bit=BI_MOD;
        else continue;
        if(m->seen&bit)goto done;
        if(dst){
            const char *v=bi_ws(val);
            if((bit==BI_VERSION||bit==BI_VENDOR)&&!strncmp(v,"null",4)&&
               (!*bi_ws(v+4)||*bi_ws(v+4)==','))strcpy(dst,"null");
            else if(!bi_string(val,dst,BI_NAME))goto done;
        }
        else if(bit==BI_IDS){if(!bi_ids(val,m))goto done;}
        else {
            if(!bi_number(val,&x,&end)||(*end&&*end!=','))goto done;
            if(bit==BI_NEXT){if(x<1||x>=65535u)goto done;m->next=(unsigned)x;}
            else {if(x>INT64_MAX)goto done;m->modified=x;}
        }
        m->seen|=bit;
    }
    /* Some older metadata writers omit the version or timestamp. Identity
     * still requires owner+vendor; missing version is an explicit fallback. */
    if(!(m->seen&BI_VERSION)){strcpy(m->version,"null");m->seen|=BI_VERSION;}
    if(!(m->seen&BI_MOD)){struct stat st;if(!stat(path,&st)&&st.st_mtime>0)m->modified=(uint64_t)st.st_mtime*1000u;m->seen|=BI_MOD;}
    if(m->seen!=BI_ALL||!bi_leaf(m->base)||!*m->name)goto done;
    for(i=0;i<m->count;i++)if(m->ids[i]>=m->next)goto done;
    ok=1;
done: if(f)fclose(f);free(buf);if(!ok)bi_meta_free(m);return ok;
}
/* Same store-name normalization as nj_lib_rms.c:rs_path. */
static int bi_target(const char *name,char out[BI_NAME])
{
    size_t n=0; int first=1;
    if(strlen(name)>=128)return 0; /* nj_lib_rms.c uses 128-byte name buffer */
    while(*name) {
        char c=*name++;
        if(c=='/'||c=='\\'){if(first)continue;c='_';}
        if((unsigned char)c<32||strchr(":*?\"<>|",c)||n+5>=BI_NAME)return 0;
        out[n++]=c;first=0;
    }
    if(!n)return 0;
    memcpy(out+n,".rms",5);
    return bi_leaf(out);
}
/* Java String.hashCode() operates on UTF-16 code units, not UTF-8 bytes. */
static int bi_java_hash(const char *s,uint32_t *out)
{
    const unsigned char *p=(const unsigned char*)s;
    uint32_t hash=0,u;unsigned k;
    while(*p){
        unsigned c=*p++;
        if(c<0x80)u=c;
        else{
            if(c>=0xc2&&c<=0xdf){u=c&31;k=1;}
            else if(c>=0xe0&&c<=0xef){u=c&15;k=2;}
            else if(c>=0xf0&&c<=0xf4){u=c&7;k=3;}
            else return 0;
            unsigned width=k;
            while(k--){if((*p&0xc0)!=0x80)return 0;u=(u<<6)|(*p++&63);}
            if((width==2&&u<0x800)||(width==3&&u<0x10000)||u>0x10ffff||
               (u>=0xd800&&u<=0xdfff))return 0;
        }
        if(u<=0xffff)hash=hash*31u+u;
        else{u-=0x10000;hash=hash*31u+0xd800u+(u>>10);hash=hash*31u+0xdc00u+(u&1023);}
    }
    *out=hash;return 1;
}
static int bi_suite_dir(const char *s,char out[BI_PATH]);
/* The old Java writer used the default charset for JSON. On the device,
 * unmappable characters became literal '?', even though the directory
 * was generated from the original UTF-8 suite name. Match only this
 * specific loss pattern; never treat '?' as an arbitrary wildcard. */
static int bi_lossy_identity(const char *stored,const char *expected)
{
    const unsigned char *a=(const unsigned char*)stored,*b=(const unsigned char*)expected;
    uint32_t dummy;unsigned n,i;int lost=0;
    if(!bi_java_hash(expected,&dummy))return 0;
    while(*b){
        if(*b<0x80){
            if(*a!=*b)return 0;
            a++;b++;continue;
        }
        n=*b<0xe0?2u:*b<0xf0?3u:4u;
        if(*a=='?'){lost=1;a++;b+=n;continue;}
        for(i=0;i<n;i++)if(*a++!=*b++)return 0;
    }
    return lost&&!*a;
}
/* FreeJ2ME generateBaseName prefixes every JSON store filename with
 * ownerHashcode(vendor, suite) = vendor.hashCode() ^ suite.hashCode().
 * Recover a lossy owner/vendor only if BOTH the complete encoded suite
 * directory and this original vendor/suite hash agree. */
static int bi_owner_prefix(const char *base,const char *suite,const char *vendor)
{
    uint32_t sh,vh;char expected[9];
    if(strlen(base)<8||!bi_java_hash(suite,&sh)||!bi_java_hash(vendor,&vh))return 0;
    if(snprintf(expected,sizeof expected,"%08x",sh^vh)!=8)return 0;
    return !strncasecmp(base,expected,8);
}
/* Scan the FreeJ2ME RMS root. Exact metadata or independently verified
 * lossy-charset identity is required; reject ambiguous candidates. */
static int bi_scan_mode(const char *root,const char *dest,const char *suite,
                   const char *vendor,const char *version,bi_plan *plan,int relaxed)
{
    DIR *dirs,*files; struct dirent *d,*f; char folder[BI_PATH],path[BI_PATH],out[BI_PATH];
    char encoded[BI_PATH];int have_encoded=bi_suite_dir(suite,encoded);
    unsigned selected=0,dirs_seen=0,meta_seen=0,parsed=0,owners=0,vendors=0,versions=0,recovered=0; int result=0;
    memset(plan,0,sizeof *plan);
    if(!root||bi_kind(root)!=2||!(dirs=opendir(root))){
        fprintf(stderr,"[Legacy RMS] not accessible: %s\n",root?root:"(null)");
        return 0;
    }
    while((d=readdir(dirs))) {
        unsigned start=plan->count; int bad=0,matched=0;
        int encoded_match=have_encoded&&!strcmp(d->d_name,encoded);
        if(!bi_leaf(d->d_name)||!bi_join(folder,sizeof folder,root,d->d_name)||
           bi_kind(folder)!=2||!(files=opendir(folder)))continue;
        dirs_seen++;
        while((f=readdir(files))) {
            bi_meta m; unsigned i; char target[BI_NAME];int owner_ok,vendor_ok,loss=0;
            if(!bi_rms_name(f->d_name))continue;
            meta_seen++;
            if(!bi_leaf(f->d_name)||!bi_join(path,sizeof path,folder,f->d_name)||
               !bi_meta_read(path,&m)){bad=1;continue;}
            parsed++;
            owner_ok=!strcmp(m.owner,suite);vendor_ok=!strcmp(m.vendor,vendor);
            if(encoded_match&&(!owner_ok||!vendor_ok)&&bi_owner_prefix(m.base,suite,vendor)){
                if(!owner_ok&&bi_lossy_identity(m.owner,suite)){owner_ok=1;loss=1;}
                if(!vendor_ok&&bi_lossy_identity(m.vendor,vendor)){vendor_ok=1;loss=1;}
            }
            if(owner_ok){
                owners++;
                if(vendor_ok){vendors++;if(!strcmp(m.version,version))versions++;}
                fprintf(stderr,"[Legacy RMS] owner match: %s, vendor='%s', version='%s'\n",path,m.vendor,m.version);
            }
            /* Stores from another game/version sharing the FreeJ2ME folder
             * do not poison the exact match; never copy them. */
            if(!owner_ok||!vendor_ok||(!relaxed&&strcmp(m.version,version))){bi_meta_free(&m);continue;}
            matched=1;
            if(loss){
                plan->encoding_recovered=1;recovered++;
                fprintf(stderr,"[Legacy RMS] recovered charset-damaged identity using exact suite directory and vendor/suite filename hash: %s\n",path);
            }
            if(!plan->source_version[0])snprintf(plan->source_version,sizeof plan->source_version,"%s",m.version);
            else if(strcmp(plan->source_version,m.version)){bad=1;bi_meta_free(&m);continue;}
            if(strcmp(m.version,version))plan->version_mismatch=1;
            if(strlen(m.base)+4!=strlen(f->d_name)||strncasecmp(m.base,f->d_name,strlen(m.base))||
               !bi_target(m.name,target)||plan->count>=BI_MAX_STORES){bad=1;bi_meta_free(&m);continue;}
            for(i=start;i<plan->count;i++)if(!strcasecmp(target,plan->item[i].target))break;
            if(i!=plan->count){bad=1;bi_meta_free(&m);continue;}
            strcpy(plan->item[plan->count].source,path);
            strcpy(plan->item[plan->count++].target,target);
            bi_meta_free(&m);
        }
        closedir(files);
        if(matched){if(bad||selected++){result=-1;goto done;}}
    }
    for(unsigned i=0;i<plan->count;i++){
        int k;
        if(!bi_join(out,sizeof out,dest,plan->item[i].target)||strlen(out)>=320||(k=bi_kind(out))<0||k==2){result=-1;goto done;}
        if(k==1)plan->conflicts++;
    }
    result=(int)plan->count;
done:
    closedir(dirs);
    fprintf(stderr,"[Legacy RMS] root='%s' suite='%s' vendor='%s' version='%s' fallback=%d folders=%u metadata=%u parsed=%u owner=%u vendor=%u version=%u recovered=%u result=%d\n",
            root,suite,vendor,version,relaxed,dirs_seen,meta_seen,parsed,owners,vendors,versions,recovered,result);
    if(result<0)memset(plan,0,sizeof *plan);return result;
}
static int bi_scan(const char *root,const char *dest,const char *suite,
                   const char *vendor,const char *version,bi_plan *plan)
{
    return bi_scan_mode(root,dest,suite,vendor,version,plan,0);
}
/* Older FreeJ2ME stores have no JSON header or owner identity. They are
 * safe to offer only from an exactly-derived suite directory, never from
 * a fuzzy search of file names. The second confirmation is mandatory. */
typedef struct {
    uint16_t count,next,ids[4096],lens[4096];
    long offs[4096];
    uint64_t modified;
} bi_old;
static int bi_old_read(FILE *f,unsigned n,uint64_t *v){
    int c;*v=0;while(n--){if((c=fgetc(f))==EOF)return 0;*v=(*v<<8)|(unsigned)c;}return 1;
}
static int bi_old_probe(const char *path,bi_old *o)
{
    FILE *f=NULL;long size,pos,tail;uint64_t x;unsigned i,j;int ok=0;
    struct stat st;
    memset(o,0,sizeof *o);
    if(bi_kind(path)!=1||stat(path,&st)||st.st_size<6||st.st_size>BI_MAX_TOTAL||
       !(f=fopen(path,"rb")))goto done;
    size=(long)st.st_size;
    if(!bi_old_read(f,2,&x)||!bi_old_read(f,2,&x)||!x||x>=65535u)goto done;
    o->next=(uint16_t)x;
    if(!bi_old_read(f,2,&x)||x>4096u)goto done;o->count=(uint16_t)x;
    for(i=0;i<o->count;i++){
        if(!bi_old_read(f,2,&x))goto done;o->lens[i]=(uint16_t)x;
        pos=ftell(f);if(pos<0||pos>size||x>(uint64_t)(size-pos))goto done;
        o->offs[i]=pos;
        if(fseek(f,(long)x,SEEK_CUR))goto done;
    }
    pos=ftell(f);if(pos<0||pos>size)goto done;tail=size-pos;
    /* Source implements: version, nextId, count, lengths+payloads, optional
     * timestamp and optional 32-bit record IDs. Reject partial trailers. */
    if(tail!=0&&tail!=8&&tail!=8L+4L*o->count)goto done;
    o->modified=st.st_mtime>0?(uint64_t)st.st_mtime*1000u:0;
    if(tail>=8){if(!bi_old_read(f,8,&x)||x>INT64_MAX)goto done;o->modified=x;}
    for(i=0;i<o->count;i++){
        if(tail>8){if(!bi_old_read(f,4,&x))goto done;}
        else x=i+1;
        if(!x||x>=o->next)goto done;
        for(j=0;j<i;j++)if(o->ids[j]==x)goto done;
        o->ids[i]=(uint16_t)x;
    }
    ok=(fgetc(f)==EOF&&!ferror(f));
done:if(f)fclose(f);return ok;
}
/* Implement Java String.hashCode() over UTF-16 code units, then FreeJ2ME's
 * URL-safe base64 UTF-8 directory suffix. Invalid UTF-8 cannot establish a
 * safe legacy identity, so refuse that form rather than guessing. */
static int bi_suite_dir(const char *s,char out[BI_PATH])
{
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const unsigned char *b=(const unsigned char*)s;
    uint32_t hash,acc=0;unsigned n=0,bits=0;int z;
    if(!bi_java_hash(s,&hash))return 0;
    z=snprintf(out,BI_PATH,"%08x_",hash);if(z!=9)return 0;n=9;
    while(*b){acc=(acc<<8)|*b++;bits+=8;while(bits>=6){bits-=6;
        if(n+2>=BI_PATH)return 0;out[n++]=alphabet[(acc>>bits)&63];}}
    if(bits){if(n+2>=BI_PATH)return 0;out[n++]=alphabet[(acc<<(6-bits))&63];}
    out[n]=0;return 1;
}
static int bi_scan_binary_dir(const char *folder,const char *dest,bi_plan *p)
{
    DIR *d;struct dirent *e;char path[BI_PATH],target[BI_NAME],out[BI_PATH];
    bi_old *old=NULL;unsigned i;int result=0,invalid=0;
    if(bi_kind(folder)!=2||!(d=opendir(folder)))return 0;
    memset(p,0,sizeof *p);
    old=calloc(1,sizeof *old);if(!old){closedir(d);return -1;}
    while((e=readdir(d))){
        if(!bi_leaf(e->d_name)||e->d_name[0]=='.')continue;
        /* JSON stores/record sidecars must use the normal parser. */
        if(bi_rms_name(e->d_name)){result=0;goto done;}
        if(!bi_join(path,sizeof path,folder,e->d_name)||bi_kind(path)!=1)continue;
        if(!bi_old_probe(path,old)||!bi_target(e->d_name,target)||
           p->count>=BI_MAX_STORES){invalid=1;continue;}
        for(i=0;i<p->count;i++)if(!strcasecmp(p->item[i].target,target))break;
        if(i<p->count){invalid=1;continue;}
        strcpy(p->item[p->count].source,path);
        strcpy(p->item[p->count].target,target);p->item[p->count++].old_binary=1;
    }
    if(p->count&&invalid){result=-1;goto done;}
    for(i=0;i<p->count;i++){
        int k;if(!bi_join(out,sizeof out,dest,p->item[i].target)||strlen(out)>=320||
                 (k=bi_kind(out))<0||k==2){result=-1;goto done;}
        if(k==1)p->conflicts++;
    }
    if(p->count){p->legacy_binary=1;result=(int)p->count;}
done:
    closedir(d);free(old);
    if(result<=0)memset(p,0,sizeof *p);
    if(result)fprintf(stderr,"[Legacy RMS] binary suite '%s': %d\n",folder,result);
    return result;
}
static int bi_scan_binary_root(const char *root,const char *dest,const char *suite,bi_plan *out)
{
    char encoded[BI_PATH],clean[BI_NAME],folder[BI_PATH];unsigned i;
    bi_plan *p=calloc(1,sizeof *p);int rc=0,r;
    if(!p)return -1;
    memset(out,0,sizeof *out);
    if(bi_suite_dir(suite,encoded)&&bi_join(folder,sizeof folder,root,encoded)){
        r=bi_scan_binary_dir(folder,dest,p);if(r<0){rc=-1;goto done;}if(r){*out=*p;rc=r;}
    }
    if(strlen(suite)>=sizeof clean)goto done;
    strcpy(clean,suite);
    for(i=0;clean[i];i++)if(strchr("\\/:*?\"<>|",clean[i]))clean[i]='_';
    if(bi_leaf(clean)&&bi_join(folder,sizeof folder,root,clean)){
        r=bi_scan_binary_dir(folder,dest,p);
        if(r<0||(r&&rc)){rc=-1;goto done;}
        if(r){*out=*p;rc=r;}
    }
done:free(p);if(rc<0)memset(out,0,sizeof *out);return rc;
}
/* Prefer an exact version across all established locations. Only if none
 * exist, permit a single owner+vendor match with a version warning. Never
 * silently choose between two old saves (including different locations). */
static int bi_discover(const char *primary,const char *sd,const char *dest,
                       const char *const *suites,unsigned ns,
                       const char *vendor,const char *version,bi_plan *out)
{
    static const char *const relatives[]={
        "Apps/J2ME-Value-Editor/saves/freej2me/rms",
        "Apps/J2ME-Value-Editor/saves/rms",
        "Apps/J2ME-Value-Editor/system/freej2me/rms",
        "RetroArch/saves/freej2me/rms",
        "RetroArch/.retroarch/saves/freej2me/rms",
        "RetroArch/system/freej2me/rms",
        "RetroArch/.retroarch/system/freej2me/rms",
        "Emus/JAVA/saves/freej2me/rms",
        "Saves/freej2me/rms",
        "Saves/JAVA/freej2me/rms"
    };
    bi_plan *candidate=calloc(1,sizeof *candidate);
    int result=0;unsigned pass,r,i,j;char path[BI_PATH];const char *root;
    memset(out,0,sizeof *out);
    if(!candidate)return -1;
    for(pass=0;pass<3;pass++){
        for(r=0;r<=sizeof relatives/sizeof relatives[0];r++){
            if(!r){if(!primary||!*primary)continue;root=primary;}
            else{
                if(!sd||!*sd||!bi_join(path,sizeof path,sd,relatives[r-1]))continue;
                root=path;
                if(primary&&!strcmp(primary,root))continue;
            }
            if(bi_kind(root)!=2)continue;
            for(i=0;i<ns;i++){
                if(!suites[i]||!*suites[i])continue;
                for(j=0;j<i;j++)if(suites[j]&&!strcmp(suites[i],suites[j]))break;
                if(j<i)continue;
                result=pass==2?bi_scan_binary_root(root,dest,suites[i],candidate):
                    bi_scan_mode(root,dest,suites[i],vendor,version,candidate,(int)pass);
                if(result<0)goto fail;
                if(result>0){
                    if(out->count){
                        fprintf(stderr,"[Legacy RMS] ambiguous match in multiple directories/identities; refusing automatic selection\n");
                        result=-1;goto fail;
                    }
                    *out=*candidate;
                    out->alternate_name=i!=0;
                }
            }
        }
        if(out->count){result=(int)out->count;goto done;}
    }
    result=0;
    fprintf(stderr,"[Legacy RMS] no matching store in any known legacy directory\n");
    goto done;
fail: memset(out,0,sizeof *out);
done: free(candidate);return result;
}
static int bi_u2(FILE *f,unsigned v){unsigned char b[]={v>>8,v};return fwrite(b,1,2,f)==2;}
static int bi_u4(FILE *f,uint32_t v){return bi_u2(f,v>>16)&&bi_u2(f,v);}
static int bi_u8(FILE *f,uint64_t v){return bi_u4(f,(uint32_t)(v>>32))&&bi_u4(f,(uint32_t)v);}
static int bi_convert_old(const char *src,const char *dst)
{
    bi_old *o=calloc(1,sizeof *o);FILE *in=NULL,*out=NULL;unsigned i,remain,n;
    unsigned char bytes[4096];int ok=0;
    if(!o||!bi_old_probe(src,o)||bi_kind(dst)!=0||!(in=fopen(src,"rb"))||
       !(out=fopen(dst,"wb")))goto done;
    if(fwrite("NJRS",1,4,out)!=4||!bi_u2(out,1)||!bi_u2(out,0)||
       !bi_u2(out,o->next)||!bi_u2(out,o->count))goto done;
    for(i=0;i<o->count;i++){
        if(!bi_u2(out,o->ids[i])||!bi_u2(out,o->lens[i])||fseek(in,o->offs[i],SEEK_SET))goto done;
        remain=o->lens[i];
        while(remain){n=remain>sizeof bytes?sizeof bytes:remain;
            if(fread(bytes,1,n,in)!=n||fwrite(bytes,1,n,out)!=n)goto done;remain-=n;}
    }
    if(fwrite("NJMT",1,4,out)!=4||!bi_u4(out,1)||!bi_u8(out,o->modified)||
       fflush(out)||fsync(fileno(out)))goto done;
    ok=1;
done:if(in)fclose(in);if(out&&fclose(out))ok=0;if(!ok&&out)remove(dst);free(o);return ok;
}
static int bi_data_path(const char *meta,unsigned id,char *out,size_t cap)
{
    size_t n=strlen(meta);int k;
    if(n<4||n>=cap)return 0;
    memcpy(out,meta,n-4);k=snprintf(out+n-4,cap-n+4,".%u",id);
    return k>0&&(size_t)k<cap-n+4;
}
static int bi_copy_record(FILE *out,const char *path,unsigned size)
{
    FILE *in;unsigned char b[4096]; unsigned n;int ok;
    if(bi_kind(path)!=1||!(in=fopen(path,"rb")))return 0;
    while(size){n=size>sizeof b?sizeof b:size;if(fread(b,1,n,in)!=n||fwrite(b,1,n,out)!=n){fclose(in);return 0;}size-=n;}
    ok=fgetc(in)==EOF&&!ferror(in);fclose(in);return ok;
}
static int bi_convert(const char *src,const char *dst)
{
    bi_meta m; uint32_t *lens=NULL,total=0,big=0; unsigned i; FILE *f=NULL;
    char path[BI_PATH];struct stat st;int ok=0;
    if(!bi_meta_read(src,&m))return 0;
    lens=calloc(m.count?m.count:1,sizeof(*lens));if(!lens)goto done;
    for(i=0;i<m.count;i++){
        if(!bi_data_path(src,m.ids[i],path,sizeof path)||bi_kind(path)!=1||
           stat(path,&st)||st.st_size<0||st.st_size>BI_MAX_RECORD||
           (uint64_t)total+st.st_size>BI_MAX_TOTAL)goto done;
        lens[i]=(uint32_t)st.st_size;total+=lens[i];if(lens[i]>65535u)big++;
    }
    if(big>4096u||bi_kind(dst)!=0||!(f=fopen(dst,"wb")))goto done;
    if(fwrite("NJRS",1,4,f)!=4||!bi_u2(f,1)||!bi_u2(f,0)||
       !bi_u2(f,m.next)||!bi_u2(f,m.count))goto done;
    for(i=0;i<m.count;i++){
        if(!bi_u2(f,m.ids[i])||!bi_u2(f,lens[i]>65535u?0:lens[i]))goto done;
        if(lens[i]<=65535u&&(!bi_data_path(src,m.ids[i],path,sizeof path)||!bi_copy_record(f,path,lens[i])))goto done;
    }
    if(big){
        if(fwrite("NJBG",1,4,f)!=4||!bi_u4(f,1)||!bi_u4(f,big))goto done;
        for(i=0;i<m.count;i++)if(lens[i]>65535u){
            if(!bi_u2(f,m.ids[i])||!bi_u2(f,0)||!bi_u4(f,lens[i])||
               !bi_data_path(src,m.ids[i],path,sizeof path)||!bi_copy_record(f,path,lens[i]))goto done;
        }
    }
    if(fwrite("NJMT",1,4,f)!=4||!bi_u4(f,1)||!bi_u8(f,m.modified)||fflush(f)||fsync(fileno(f)))goto done;
    ok=1;
done:if(f&&fclose(f))ok=0;if(!ok&&f)remove(dst);free(lens);bi_meta_free(&m);return ok;
}
/* Remove only the files this invocation created, never any user data. */
static int bi_stage(const char *dest,const bi_plan *p)
{
    char temp[BI_PATH],pending[BI_PATH],out[BI_PATH];unsigned i=0;int ok=0;
    if(!p->count||!bi_join(temp,sizeof temp,dest,BI_TEMP)||
       !bi_join(pending,sizeof pending,dest,BI_PENDING)||bi_kind(pending)!=0||
       bi_kind(temp)!=0||mkdir(temp,0700))return 0;
    for(;i<p->count;i++){
        if(!bi_join(out,sizeof out,temp,p->item[i].target)||
           !(p->item[i].old_binary?bi_convert_old(p->item[i].source,out):bi_convert(p->item[i].source,out)))goto done;
    }
    if(bi_kind(pending)==0&&rename(temp,pending)==0)return 1;
done:
    while(i)if(bi_join(out,sizeof out,temp,p->item[--i].target))remove(out);
    rmdir(temp);return ok;
}
/* Validate staged data before touching any target. Power loss/truncation
 * cannot silently turn a previously working save into an empty store. */
static int bi_read_num(FILE *f,unsigned n,uint32_t *v){
    int c;*v=0;while(n--){if((c=fgetc(f))==EOF)return 0;*v=(*v<<8)|(unsigned)c;}return 1;
}
static int bi_skip(FILE *f,uint32_t n){
    unsigned char b[4096];while(n){size_t k=n>sizeof b?sizeof b:n;if(fread(b,1,k,f)!=k)return 0;n-=(uint32_t)k;}return 1;
}
static int bi_validate(const char *path){
    FILE *f=fopen(path,"rb");unsigned char *ids=calloc(65536u,1);
    uint32_t ver,res,next,count,id,len,n,i;char tag[4];int ok=0;
    if(!f||!ids)goto done;
    if(fread(tag,1,4,f)!=4||memcmp(tag,"NJRS",4)||!bi_read_num(f,2,&ver)||ver!=1||
       !bi_read_num(f,2,&res)||res||!bi_read_num(f,2,&next)||!next||next>=65535u||
       !bi_read_num(f,2,&count)||count>4096u)goto done;
    for(i=0;i<count;i++){
        if(!bi_read_num(f,2,&id)||!id||id>=next||ids[id]||
           !bi_read_num(f,2,&len)||!bi_skip(f,len))goto done;
        ids[id]=len?1:2;
    }
    if(fread(tag,1,4,f)!=4)goto done;
    if(!memcmp(tag,"NJBG",4)){
        if(!bi_read_num(f,4,&ver)||ver!=1||!bi_read_num(f,4,&n)||!n||n>count)goto done;
        for(i=0;i<n;i++){
            if(!bi_read_num(f,2,&id)||!id||id>=next||ids[id]!=2||
               !bi_read_num(f,2,&res)||res||!bi_read_num(f,4,&len)||
               len<=65535u||len>BI_MAX_RECORD||!bi_skip(f,len))goto done;
            ids[id]=3;
        }
        if(fread(tag,1,4,f)!=4)goto done;
    }
    if(memcmp(tag,"NJMT",4)||!bi_read_num(f,4,&ver)||ver!=1||
       !bi_skip(f,8)||fgetc(f)!=EOF||ferror(f))goto done;
    ok=1;
done:if(f)fclose(f);free(ids);return ok;
}
/* Supply pending files only before the MIDlet thread starts. Backups are
 * separate from the RMS root so listRecordStores never exposes them. */
static int bi_apply(const char *dest)
{
    char pending[BI_PATH],backup[BI_PATH],p[BI_PATH],q[BI_PATH],r[BI_PATH],name[64];
    char (*names)[BI_NAME]=NULL; unsigned char old[BI_MAX_STORES]={0};
    DIR *dir=NULL;struct dirent *e;unsigned count=0,i=0,j,attempt;int result=-1;
    if(!bi_join(pending,sizeof pending,dest,BI_PENDING))return -1;
    if(bi_kind(pending)==0)return 0;
    if(bi_kind(pending)!=2||!(dir=opendir(pending)))return -1;
    names=calloc(BI_MAX_STORES,sizeof *names);if(!names)goto done;
    while((e=readdir(dir))){
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
        if(!bi_leaf(e->d_name)||!bi_rms_name(e->d_name)||strlen(e->d_name)>=BI_NAME||
           count>=BI_MAX_STORES||!bi_join(p,sizeof p,pending,e->d_name)||bi_kind(p)!=1||!bi_validate(p)||
           !bi_join(q,sizeof q,dest,e->d_name))goto done;
        for(j=0;j<count;j++)if(!strcasecmp(names[j],e->d_name))goto done;
        {int k=bi_kind(q);if(k!=0&&k!=1)goto done;old[count]=(unsigned char)k;}
        strcpy(names[count++],e->d_name);
    }
    closedir(dir);dir=NULL;if(!count)goto done;
    for(attempt=0;attempt<100;attempt++){
        snprintf(name,sizeof name,".legacy-rms-backup-%lld-%u",(long long)time(NULL),attempt);
        if(!bi_join(backup,sizeof backup,dest,name))goto done;
        if(bi_kind(backup)==0&&mkdir(backup,0700)==0)break;
    }
    if(attempt==100)goto done;
    for(i=0;i<count;i++){
        if(!bi_join(p,sizeof p,pending,names[i])||!bi_join(q,sizeof q,dest,names[i])||
           !bi_join(r,sizeof r,backup,names[i]))goto rollback;
        if(old[i]&&rename(q,r))goto rollback;
        if(rename(p,q)){
            if(old[i])rename(r,q);
            goto rollback;
        }
    }
    rmdir(pending);result=(int)count;goto done;
rollback:
    while(i){--i;
        if(bi_join(p,sizeof p,pending,names[i])&&bi_join(q,sizeof q,dest,names[i])&&
           bi_join(r,sizeof r,backup,names[i])){
            if(rename(q,p)==0&&old[i])rename(r,q);
        }
    }
done:if(dir)closedir(dir);free(names);return result;
}
#else
/* Legacy path layout is only present on the Linux handheld. */
static int bi_apply(const char *dest){(void)dest;return 0;}
#endif
