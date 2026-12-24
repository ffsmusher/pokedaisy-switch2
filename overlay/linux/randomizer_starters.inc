// Port of Blz.compressTo. Preserve the exact stored length and verify the
// result before exporting. Never move the file table or the secure area.
static void pack(View target,const Bytes &raw) {
    int n=int(raw.size()), size=int(target.n);
    check(n>=size && size>8);
    Bytes r(raw.rbegin(),raw.rend());
    vector<int> head(65536,-1),prev(n,-1),length(n),distance(n),cost(n+1);
    for(int i=0;i+2<n;i++) {
        unsigned h=(r[i]<<8)^(r[i+1]<<4)^r[i+2];
        prev[i]=head[h]; head[h]=i;
        int steps=0;
        for(int j=prev[i];j>=0 && i-j<=4098 && steps++<256;j=prev[j]) {
            if(i-j<3) continue;
            int l=0;
            while(l<18 && i+l<n && r[i+l]==r[j+l]) ++l;
            if(l>length[i]) { length[i]=l; distance[i]=i-j; }
            if(l==18) break;
        }
    }
    for(int i=n-1;i>=0;i--) {
        cost[i]=9+cost[i+1];
        int longest=length[i]; length[i]=1;
        for(int l=3;l<=longest;l++) if(17+cost[i+l]<cost[i]) {
            cost[i]=17+cost[i+l]; length[i]=l;
        }
    }
    Bytes stream;
    int low=0, flag=0;
    for(int i=0,t=0;i<n;t++) {
        if(t%8==0) { flag=int(stream.size()); stream.push_back(0); }
        int len=length[i];
        if(len==1) stream.push_back(r[i]);
        else {
            int word=((len-3)<<12)|(distance[i]-3);
            stream[flag]|=128>>(t%8);
            stream.push_back(word>>8); stream.push_back(word&255);
        }
        i+=len;
        int diff=int(stream.size())-i;
        if(diff>low) continue;
        low=diff;
        int pad=size-n-8-diff;
        if(pad<0||pad>247) continue;
        int keep=n-i;
        memcpy(target.p,raw.data(),keep);
        reverse_copy(stream.begin(),stream.end(),target.p+keep);
        memset(target.p+size-8-pad,255,pad);
        unsigned header=(size-keep)|(unsigned(pad+8)<<24);
        target.put(size-8,header); target.put(size-6,header>>16);
        target.put(size-4,n-size); target.put(size-2,(n-size)>>16);
        check(unpack(target)==raw);
        return;
    }
    throw "Starter data does not fit. Try another seed.";
}

struct Site { int member, offset, slot; };
#include "randomizer_sites.inc"
using Words=vector<unsigned>;
struct Message {
    View data;
    unsigned key;
    Message(View file,int i):key((i+1)*596947u) {
        check(i<int(file.word(0)));
        unsigned mask=(765u*(i+1)*file.word(2))&65535;
        mask|=mask<<16;
        data=file.sub(file.dword(4+8*i)^mask,2ull*(file.dword(8+8*i)^mask));
    }
    Words read(bool plain=false) const {
        Words out;
        for(size_t j=0;j<data.n/2;) {
            unsigned v=data.word(2*j)^((key+18749*j)&65535);
            ++j;
            if(v==65535) break;
            if(v==65534 && plain) {
                ++j;
                unsigned count=data.word(2*j)^((key+18749*j)&65535);
                j+=1+count;
            } else out.push_back(v);
        }
        return out;
    }
    void write(Words words) const {
        check(words.size()<=data.n/2);
        words.resize(data.n/2,65535);
        for(size_t i=0;i<words.size();i++) data.put(i*2,words[i]^(key+18749*i));
    }
};

static void dsStarters(View b,const Game &g,const int *choice) {
    Cart cart(b);
    bool pt=g.code[0]=='C', hg=g.gen==4&&!pt, sequel=g.code[2]=='D'||g.code[2]=='E';
    bool compressed=false;
    auto blob=cart.overlay(pt?78:hg?61:sequel?316:223,compressed);
    Bytes raw;
    if(compressed) raw=unpack(blob);
    auto overlay=compressed?view(raw):blob;
    int base=pt?0x1bc0:hg?0x1a98:sequel?0x2c14:0x3170;
    for(int i=0;i<3;i++) {
        overlay.put(base+i*(g.gen==5?2:4),choice[i]);
        if(g.gen==4) overlay.put(base+i*4+2,0);
    }
    if(g.gen==5) {
        Narc scripts(cart.path(sequel?"/a/0/5/6":"/a/0/5/7"));
        auto apply=[&](const Site &site){ scripts[site.member].put(site.offset,choice[site.slot]); };
        if(sequel) for(auto &site:B2W2) apply(site);
        else for(auto &site:BW) apply(site);
    } else {
        if(hg) {
            auto arm=cart.rom.sub(b.dword(32),b.dword(44));
            auto code=unpack(arm);
            for(int i=0;i<3;i++) {
                view(code).put(0x108514+i*4,choice[i]);
                view(code).put(0x108516+i*4,0);
            }
            pack(arm,code);
        } else {
            // Platinum builds its three starter sprites in overlay 78.
            auto table=b.sub(b.dword(80),b.dword(84));
            size_t k=0;
            while(table.dword(k)!=78) k+=32;
            unsigned ram=table.dword(k+4);
            Words code={0x2481,0xa4,0x192c,0x2600,0x1c30};
            code.reserve(21);
            auto call=[&](unsigned dest) {
                unsigned rel=dest-(ram+0x690+2*code.size()+4);
                code.push_back(0xf000|((rel>>12)&2047));
                code.push_back(0xf800|((rel>>1)&2047));
            };
            call(0x021d291c);
            code.insert(code.end(),{0x1c02,0x1c20,0x1c29});
            call(0x021d1468);
            code.insert(code.end(),{0x3404,0x3601,0x2e03,0xdbf3});
            code.resize(21,0x46c0);
            for(size_t j=0;j<code.size();j++) overlay.put(0x690+j*2,code[j]);
        }
        Narc messages(cart.path(pt?"/msgdata/pl_msg.narc":"/a/0/2/7"));
        View names=messages[pt?412:237], file=messages[pt?360:190];
        for(int i=0;i<3;i++) {
            auto name=Message(names,choice[i]).read();
            Message line(file,i+1);
            auto old=line.read();
            if(pt) {
                size_t j=0;
                while(j<old.size()&&old[j]!=0x1ab) {
                    if(old[j]==65534) { check(j+2<old.size()); j+=3+old[j+2]; }
                    else ++j;
                }
                check(j<old.size());
                name.insert(name.end(),old.begin()+j,old.end());
                line.write(name);
            } else {
                auto plain=line.read(true);
                auto cut=find(old.begin(),old.end(),65534);
                check(!plain.empty() && cut!=old.end());
                Words text(old.begin(),cut);
                text.insert(text.end(),name.begin(),name.end());
                text.push_back(plain.back()); line.write(text);
                Message ball(file,4+i);
                auto words=ball.read(true);
                Words suffix={0x1de,0x14d,0x157};
                auto loc=search(words.begin(),words.end(),suffix.begin(),suffix.end());
                check(loc!=words.end());
                name.insert(name.end(),loc,words.end()); ball.write(name);
            }
        }
    }
    if(compressed) pack(blob,raw);
}
