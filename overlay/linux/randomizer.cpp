// Native Switch port of PokeDaisy 1.7.2's GbRandomizer, RomRandomizer,
// DsRandomizer and SpeciesPicker. Offsets refer to verified English releases.
#include "randomizer.h"
extern "C" {
#include "pd_sha1.h"
#include "rom_zip.h"
}
#include <algorithm>
#include <array>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <random>
#include <numeric>

namespace {
using namespace std;
using Byte = uint8_t;
using Bytes = vector<Byte>;
struct Game {
    const char *title, *hash;
    int gen;
    int wild[6], trainers, classes, stats, dex, mew, end, learn;
    vector<pair<int,int>> starts;
    int dialogue[3] = {}, names = 0;
    const char *code = "";
};
#include "randomizer_games.inc"
void check(bool ok) { if (!ok) throw "Unsupported or damaged ROM."; }
struct View {
    Byte *p = nullptr;
    size_t n = 0;
    View sub(size_t a, size_t len) const {
        check(a <= n && len <= n-a);
        return {p+a,len};
    }
    Byte &operator[](size_t i) const { check(i<n); return p[i]; }
    unsigned word(size_t a) const { return (*this)[a] | unsigned((*this)[a+1])<<8; }
    unsigned dword(size_t a) const { return word(a) | word(a+2)<<16; }
    void put(size_t a, unsigned v) const { (*this)[a]=v; (*this)[a+1]=v>>8; }
    bool tag(size_t a,const char *v) const { return !memcmp(sub(a,4).p,v,4); }
};
View view(Bytes &b) { return {b.data(), b.size()}; }
string digest(initializer_list<View> parts) {
    pd_sha1 sha;
    pd_sha1_init(&sha);
    for(auto a:parts) if(a.n) pd_sha1_update(&sha,a.p,a.n);
    char out[41];
    pd_sha1_hex(&sha,out);
    return out;
}

// Nitro filesystem and archive readers, with offsets relative to their parent.
struct Cart {
    View rom, fnt, fat;
    Cart(View b):rom(b),fnt(b.sub(b.dword(64),b.dword(68))),fat(b.sub(b.dword(72),b.dword(76))) {}
    View file(size_t id) const {
        size_t a=fat.dword(id*8), end=fat.dword(id*8+4);
        check(a>=0x200 && end>=a && end-a<=32*1024*1024);
        return rom.sub(a,end-a);
    }
    View path(string name) const {
        unsigned dir=0;
        for(size_t begin=1;begin<name.size();) {
            size_t slash=name.find('/',begin);
            string part=name.substr(begin,slash-begin);
            size_t at=fnt.dword(dir*8), id=fnt.word(dir*8+4);
            for(;;) {
                int h=fnt[at++], len=h&127;
                check(len>0);
                View text=fnt.sub(at,len);
                at+=len;
                bool match=part.size()==text.n && !memcmp(text.p,part.data(),text.n);
                if(h&128) {
                    unsigned child=fnt.word(at)&4095;
                    at+=2;
                    if(match) { check(slash!=string::npos); dir=child; begin=slash+1; break; }
                } else {
                    if(match) { check(slash==string::npos); return file(id); }
                    ++id;
                }
            }
        }
        throw "Missing game data.";
    }
    View overlay(unsigned id,bool &packed) const {
        auto table=rom.sub(rom.dword(80),rom.dword(84));
        for(size_t i=0;i+32<=table.n;i+=32) if(table.dword(i)==id) {
            packed=table[i+31]&1;
            return file(table.dword(i+24));
        }
        throw "Missing DS overlay.";
    }
};
struct Narc {
    View raw, data;
    int count;
    explicit Narc(View v):raw(v),count(v.word(24)) {
        check(v.tag(0,"NARC") && v.tag(16,"BTAF"));
        size_t names=16ull+v.dword(20);
        check(names>=28u+8u*count && v.tag(names,"BTNF"));
        size_t images=names+v.dword(names+4);
        check(v.tag(images,"GMIF"));
        data=v.sub(images+8,v.n-images-8);
    }
    View operator[](int i) const {
        check(i>=0 && i<count);
        size_t a=raw.dword(28+8*i), b=raw.dword(32+8*i);
        check(a<=b);
        return data.sub(a,b-a);
    }
};
Bytes unpack(View in) {
    check(in.n>=8 && in.n<=16*1024*1024);
    unsigned head=in.dword(in.n-8), extra=in.dword(in.n-4);
    size_t len=head&0xffffff, footer=head>>24;
    check(extra<=16*1024*1024 && footer>=8 && footer<=len && len<=in.n);
    Bytes out(in.n+extra);
    memcpy(out.data(),in.p,in.n);
    size_t src=in.n-footer, dst=out.size(), end=in.n-len;
    while(src>end) {
        int flags=in[--src];
        for(int bit=128;bit && src>end;bit>>=1) {
            if(flags&bit) {
                check(src>=end+2);
                unsigned token=in.word(src-=2), distance=(token&4095)+3;
                for(unsigned k=0;k<(token>>12)+3;k++) {
                    check(dst>end && dst-1+distance<out.size());
                    --dst; out[dst]=out[dst+distance];
                }
            } else { check(dst>end); out[--dst]=in[--src]; }
        }
    }
    check(dst==end);
    return out;
}

struct DsData {
    View wild,party,heads,personal,learn;
    DsData(View w,View p,View h,View s,View l):wild(w),party(p),heads(h),personal(s),learn(l) {}
    DsData(View b,const Game &g) {
        Cart cart(b);
        bool pt=g.code[0]=='C', hg=g.gen==4&&!pt, sequel=g.code[2]=='D'||g.code[2]=='E';
        bool compressed=false;
        View overlay=cart.overlay(pt?78:hg?61:sequel?316:223,compressed);
        Bytes arm,expanded;
        if(hg) arm=unpack(b.sub(b.dword(32),b.dword(44)));
        if(compressed) { check(!pt); expanded=unpack(overlay); overlay=view(expanded); }
        wild=cart.path(pt?"/fielddata/encountdata/pl_enc_data.narc":hg?(g.code[2]=='G'?"/a/1/3/6":"/a/0/3/7"):sequel?"/a/1/2/7":"/a/1/2/6");
        heads=cart.path(pt?"/poketool/trainer/trdata.narc":hg?"/a/0/5/5":sequel?"/a/0/9/1":"/a/0/9/2");
        party=cart.path(pt?"/poketool/trainer/trpoke.narc":hg?"/a/0/5/6":sequel?"/a/0/9/2":"/a/0/9/3");
        personal=cart.path(pt?"/poketool/personal/pl_personal.narc":hg?"/a/0/0/2":"/a/0/1/6");
        learn=cart.path(pt?"/poketool/personal/wotbl.narc":hg?"/a/0/3/3":"/a/0/1/8");
        View evo=cart.path(pt?"/poketool/personal/evo.narc":hg?"/a/0/3/4":"/a/0/1/9");
        View text=g.gen==4?cart.path(pt?"/msgdata/pl_msg.narc":"/a/0/2/7"):View{};
        View scripts=cart.path(pt?"/fielddata/script/scr_seq.narc":hg?"/a/0/1/2":sequel?"/a/0/5/6":"/a/0/5/7");
        // Same order and decompressed data as DsRandomizer.Files.hash(false).
        check(digest({pt?overlay:View{},wild,party,text,g.gen==5?scripts:View{},view(arm),
                      pt?View{}:overlay,personal,learn,g.gen==4?scripts:View{},evo})==g.hash);
    }
};

#include "randomizer_starters.inc"

struct Engine {
    const Game &g;
    View b;
    const int *o;
    mt19937 rng;
    int gen;
    vector<int> pool;
    array<int,650> total{},type{},other{},mapped{};
    array<View,650> stats{},moves{};
    set<int> used;
    bool changed=false;
    Engine(const Game &game,View rom,const random_options &cfg)
        :g(game),b(rom),o(cfg.value),rng(cfg.seed),gen(g.gen) {}
    int draw(int count) { check(count>0); return rng()%count; }
    int gbptr(int at) const { return (at&~16383)+int(b.word(at))-16384; }
    int gbaptr(int at) const { return int(b.dword(at))-0x8000000; }
    bool valid(unsigned id) const { return id<total.size() && total[id]; }
    bool legend(int n) const {
        return (n>=144&&n<=146)||n==150||n==151||(n>=243&&n<=245)||
               (n>=249&&n<=251)||(gen==3?(n>=401&&n<=410):
               ((n>=377&&n<=386)||(n>=480&&n<=494)||(n>=638&&n<=649)));
    }
    void species(int id,int dex,View record) {
        stats[id]=record;
        int count=gen==1?5:6;
        for(int j=0;j<count;j++) total[id]+=record[j];
        type[id]=record[count]; other[id]=record[count+1];
        if(total[id] && (!o[R_NO_LEGENDS] || !legend(dex))) pool.push_back(id);
    }
    int pick(int original,bool trainer=false,bool starter=false) {
        vector<int> candidates;
        for(int id:pool) {
            if(starter && legend(gen==1?b[g.dex+id-1]:id)) continue;
            if(trainer && o[R_TYPE] && type[id]!=type[original] && type[id]!=other[original] &&
               other[id]!=type[original] && other[id]!=other[original]) continue;
            if(!trainer && (starter||o[R_UNIQUE]) && used.count(id)) continue;
            candidates.push_back(id);
        }
        if(candidates.empty()) { check(!starter); candidates=pool; }
        if(o[R_STRENGTH] && !starter) {
            vector<int> near;
            for(int pct=10;pct<=55;pct+=5) {
                near.clear();
                for(int id:candidates)
                    if(abs(total[id]-total[original])*100<=total[original]*pct) near.push_back(id);
                if(near.size()>=6) break;
            }
            if(!near.empty()) candidates.swap(near);
        }
        int chosen=candidates[draw(int(candidates.size()))];
        if(!trainer) used.insert(chosen);
        return chosen;
    }
    void area() {
        if(o[R_WILD]!=3) mapped.fill(0);
        used.clear();
    }
    void level(Byte &v,int option) {
        if(!v||v>100||!o[option]) return;
        int pct[]={0,10,25,50};
        int result=min(100,(v*(100+pct[o[option]])+50)/100);
        changed|=v!=result;
        v=result;
    }
    void wild(View v,int at,int width) {
        if(!o[R_WILD]) return;
        unsigned old=width==1?v[at]:v.word(at);
        if(gen>=4) old&=gen==5?2047:1023;
        if(!valid(old)) return;
        int &next=mapped[old];
        if(!next||o[R_WILD]==1) next=pick(old);
        changed|=unsigned(next)!=old;
        if(width==1) v[at]=next;
        else { v.put(at,next); if(width==4) v.put(at+2,0); }
    }
    void trainer(View v,int at,int lv,int moveAt) {
        int id=gen<3?v[at]:v.word(at);
        if(gen>=4) id&=gen==5?2047:1023;
        if(!valid(id)) return;
        if(lv>=0) level(v[lv],R_TRAIN_LEVEL);
        if(!o[R_TRAINERS]) return;
        int now=pick(id,true);
        changed|=now!=id;
        if(gen<3) v[at]=now;
        else v.put(at,now);
        if(gen==5) v.put(at+2,0);
        if(moveAt<0) return;
        vector<int> known;
        View list=moves[now];
        int step=gen==5?4:2;
        for(size_t i=0;i+step<=list.n;i+=step) {
            int x=list.word(i);
            if(x==65535||(gen==2&&!list[i])) break;
            int l=gen==2?list[i]:gen==5?list.word(i+2):x>>9;
            int m=gen==2?list[i+1]:gen==5?x:x&511;
            if(l>v[lv]) break;
            if(m && find(known.begin(),known.end(),m)==known.end()) known.push_back(m);
        }
        for(int k=0;k<4;k++) {
            size_t j=max(0,int(known.size())-4)+k;
            int m=j<known.size()?known[j]:0;
            if(gen==2) v[moveAt+k]=m;
            else v.put(moveAt+2*k,m);
        }
    }
    void attributes() {
        vector<int> abilities;
        int first=gen==3?22:gen==4?22:24;
        for(View r:stats) if(r.n && gen>=3)
            for(int j=first;j<first+(gen==5?3:2);j++)
                if(r[j] && r[j]!=25 && find(abilities.begin(),abilities.end(),r[j])==abilities.end())
                    abilities.push_back(r[j]);
        for(View r:stats) if(r.n) {
            if(o[R_STATS]) for(int j=gen==1?4:5;j>0;j--) {
                int k=draw(j+1);
                changed|=r[j]!=r[k];
                swap(r[j],r[k]);
            }
            if(gen>=3 && o[R_ABILITIES]) for(int j=first;j<first+(gen==5?3:2);j++)
                if(r[j]) {
                    int a=abilities[draw(int(abilities.size()))];
                    changed|=r[j]!=a; r[j]=a;
                }
        }
    }
    void starters() {
        if(!o[R_STARTERS]) return;
        if(gen<4 && g.starts.empty()) throw "Starters unavailable for this game. Turn them off.";
        used.clear();
        int choice[3];
        for(int &v:choice) v=pick(0,false,true);
        if(gen>=4) dsStarters(b,g,choice);
        for(auto site:g.starts) {
            int id=choice[site.first], at=site.second;
            if(gen==3) b.put(at,id); else b[at]=id;
        }
        if(g.names) for(int i=0;i<3;i++) {
            size_t at=g.dialogue[i], end=at;
            while(b[end]!=255) end++;
            while(b[end+1]==255) end++;
            Bytes text;
            auto name=[&]() {
                int pos=g.names+choice[i]*11;
                for(int j=0;j<10 && b[pos+j]!=255;j++) text.push_back(b[pos+j]);
            };
            auto add=[&](string s) {
                for(char c:s) text.push_back(c>='a'?0xd5+c-'a':c>='A'?0xbb+c-'A':
                    c==' '?0:c=='.'?0xad:c==','?0xb8:c=='?'?0xac:0xb4);
            };
            name(); add(" is your choice."); text.push_back(251); add("So, ");
            text.push_back(253); text.push_back(1); add(", you'll go with"); text.push_back(254); name(); add("?");
            check(at+text.size()<=end);
            fill(b.p+at,b.p+end+1,255); copy(text.begin(),text.end(),b.p+at);
        }
        changed=true;
    }
    void gb() {
        for(int id=1;id<=(gen==1?190:251);id++) {
            int dex=gen==1?b[g.dex+id-1]:id;
            if(!dex) continue;
            int at=dex==151&&g.mew?g.mew:g.stats+(dex-1)*(gen==1?28:32);
            species(id,dex,b.sub(at+1,gen==1?27:31));
            if(gen==2) {
                int q=gbptr(g.learn+2*(id-1));
                while(b[q]) q+=b[q]==5?4:3;
                ++q; moves[id]=b.sub(q,b.n-q);
            }
        }
        starters();
        if(gen==1) {
            set<int> seen;
            for(int p=g.wild[0];b.word(p)!=65535;p+=2) {
                int a=gbptr(p);
                if(!seen.insert(a).second) continue;
                area();
                for(int k=0;k<2;k++) if(b[a++])
                    for(int j=0;j<10;j++,a+=2) { wild(b,a+1,1); level(b[a],R_WILD_LEVEL); }
            }
        } else for(int base:g.wild) {
            bool grass=base>0;
            for(int a=abs(base);b[a]!=255;a+=grass?47:9) {
                area();
                for(int j=0;j<(grass?21:3);j++) {
                    int pos=a+(grass?5:3)+j*2;
                    wild(b,pos+1,1); level(b[pos],R_WILD_LEVEL);
                }
            }
        }
        set<int> starts;
        for(int i=0;i<g.classes;i++) starts.insert(gbptr(g.trainers+i*2));
        for(auto it=starts.begin();it!=starts.end();++it) {
            int end=next(it)==starts.end()?(g.end?g.end:int(b.n)):*next(it);
            for(int p=*it;p<end;) {
                int q=p, flags=0, shared=-1;
                if(gen==2) {
                    while(q<end && q-p<=12 && b[q]!=80) ++q;
                    if(q+2>=end || b[q++]!=80 || (flags=b[q++])>3) break;
                } else if(b[q++]!=255) shared=p;
                int count=0, stride=shared>=0?1:2+((flags&2)?1:0)+((flags&1)?4:0);
                int first=q;
                while(q<end && b[q]!=(gen==1?0:255) && count<7) {
                    int l=b[shared>=0?shared:q];
                    if(l<1||l>100||q+stride>end||!valid(b[q+(shared<0)])) break;
                    q+=stride; ++count;
                }
                if(!count||count>6||q>=end||b[q]!=(gen==1?0:255)) break;
                if(shared>=0) level(b[shared],R_TRAIN_LEVEL);
                for(int j=first;j<q;j+=stride)
                    trainer(b,j+(shared<0),shared>=0?-1:j,flags&1?j+2+bool(flags&2):-1);
                p=q+1;
            }
        }
        attributes();
        unsigned sum=0;
        for(size_t i=0;i<b.n;i++) if(i!=334&&i!=335) sum+=b[i];
        b[334]=sum>>8; b[335]=sum;
    }
    void gba() {
        for(int id=1;id<=411;id++) if(id<=251||id>=277) {
            species(id,id,b.sub(g.stats+id*28,28));
            int p=gbaptr(g.learn+4*id);
            moves[id]=b.sub(p,b.n-p);
        }
        starters();
        set<int> seen;
        for(int h=g.wild[0];b.word(h)!=65535;h+=20) {
            area();
            int counts[]={12,5,5,10};
            for(int k=0;k<4;k++) {
                int info=gbaptr(h+4+k*4);
                if(info<0 || size_t(info)+8>b.n || !b[info]) continue;
                int p=gbaptr(info+4);
                if(!seen.insert(p).second) continue;
                for(int i=0;i<counts[k];i++,p+=4) {
                    wild(b,p+2,2); level(b[p],R_WILD_LEVEL); level(b[p+1],R_WILD_LEVEL);
                }
            }
        }
        for(int t=1;t<g.classes;t++) {
            int at=g.trainers+t*40,flags=b[at],p=gbaptr(at+36);
            for(int i=0;i<b[at+32];i++,p+=(flags&1)?16:8)
                trainer(b,p+4,p+2,flags&1?p+((flags&2)?8:6):-1);
        }
        attributes();
    }

    void ds(const DsData &files) {
        Narc personal(files.personal), learn(files.learn), enc(files.wild), data(files.heads), parties(files.party);
        for(int i=1;i<=(gen==5?649:493);i++) {
            species(i,i,personal[i]);
            moves[i]=learn[i];
        }
        starters();
        for(int m=0;m<enc.count;m++) {
            auto r=enc[m];
            area();
            if(gen==5) {
                for(size_t block=0;block+232<=r.n;block+=232)
                    for(int j=0;j<56;j++) {
                        int pos=int(block)+8+j*4;
                        wild(r,pos,2);
                        level(r[pos+2],R_WILD_LEVEL); level(r[pos+3],R_WILD_LEVEL);
                    }
            } else if(g.code[0]=='C') {
                if(r.n<424) continue;
                for(int i=8;i<=96;i+=8) { wild(r,i,4); level(r[i-4],R_WILD_LEVEL); }
                for(int i=100;i<=136;i+=4) wild(r,i,4);
                for(int i=164;i<=200;i+=4) wild(r,i,4);
                for(int base:{204,292,336,380}) for(int i=base+8;i<=base+40;i+=8) {
                    wild(r,i,4); level(r[i-4],R_WILD_LEVEL); level(r[i-3],R_WILD_LEVEL);
                }
            } else if(r.n>=196) {
                for(int i=8;i<20;i++) level(r[i],R_WILD_LEVEL);
                for(int i=20;i<=98;i+=2) wild(r,i,2);
                for(int i=102;i<=186;i+=4) {
                    wild(r,i,2); level(r[i-2],R_WILD_LEVEL); level(r[i-1],R_WILD_LEVEL);
                }
                for(int i=188;i<=194;i+=2) wild(r,i,2);
            }
        }
        for(int i=0;i<min(data.count,parties.count);i++) {
            auto head=data[i], team=parties[i];
            if(head.n<4) continue;
            int flags=head[0],item=flags&2, stride=8+item+((flags&1)?8:0);
            if(head[3]>6 || team.n<size_t(head[3]*stride)) continue;
            for(int j=0;j<head[3];j++) {
                int pos=j*stride;
                trainer(team,pos+4,pos+2,flags&1?pos+(gen==5?8:6)+item:-1);
            }
        }
        attributes();
    }
};

struct Input {
    Bytes bytes;
    size_t limit;
    static bool take(void *ptr,const void *data,size_t n) {
        auto &in=*static_cast<Input*>(ptr);
        if(n>in.limit-in.bytes.size()) return false;
        try {
            auto p=static_cast<const Byte*>(data);
            in.bytes.insert(in.bytes.end(),p,p+n);
            return true;
        } catch(...) { return false; }
    }
};
const Game &identify(View b,bool ds) {
    if(ds) {
        for(auto &g:games)
            if(g.gen>=4 && b.tag(12,g.code) && b[30]==(g.code[0]=='C')) return g;
    } else {
        string hash=digest({b});
        for(auto &g:games) if(g.gen<4 && hash==g.hash) return g;
    }
    throw "Use a supported, original English retail ROM.";
}

void saveCopy(const string &path,View b) {
    int flags=O_WRONLY|O_CREAT|O_EXCL;
#ifdef O_BINARY
    flags|=O_BINARY;
#endif
    int fd=open(path.c_str(),flags,0666);
    if(fd<0) {
        if(errno==EEXIST) throw "Copy exists. Choose another seed.";
        throw "Cannot create a copy in the ROM folder.";
    }
    size_t at=0;
    while(at<b.n) {
        auto n=write(fd,b.p+at,min<size_t>(b.n-at,1024*1024));
        if(n<=0) break;
        at+=n;
    }
    if(close(fd)!=0 || at!=b.n) {
        remove(path.c_str());
        throw "Write failed. Check free space on the SD card.";
    }
}
} // namespace

extern "C" bool random_copy(const char *path,int hint,const random_options *options,char *result,size_t capacity) {
    try {
        bool ds=hint==4;
        Input in{{},ds?512u<<20:32u<<20};
        if(!rom_read(path,Input::take,&in)) throw "Could not read the game. Check the file and free memory.";
        auto b=view(in.bytes);
        const Game &game=identify(b,ds);
        auto engine=make_unique<Engine>(game,b,*options);
        if(ds) {
            DsData files(b,game);
            engine->ds(files);
        } else if(game.gen==3) engine->gba();
        else engine->gb();
        if(!engine->changed) throw "No changes. Enable a randomization option.";
        string root(path);
        root.resize(root.find_last_of("/\\")+1);
        string name=string(game.title)+" - Random "+to_string(options->seed)+
                    (ds?".nds":game.gen==3?".gba":game.gen==2?".gbc":".gb");
        saveCopy(root+name,b);
        snprintf(result,capacity,"Created %s",name.c_str());
        return true;
    } catch(const char *message) { snprintf(result,capacity,"%s",message); }
      catch(...) { snprintf(result,capacity,"Not enough memory or invalid game data."); }
    return false;
}
