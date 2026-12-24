// Native host checks. Never save ROM contents or use the production output path.
#include "../overlay/linux/randomizer.cpp"
#include <cassert>
extern "C" bool rom_read(const char *path,bool (*take)(void*,const void*,size_t),void *ctx) {
    FILE *f=fopen(path,"rb");
    if(!f) return false;
    Bytes buffer(1024*1024);
    bool ok=true;
    while(size_t n=fread(buffer.data(),1,buffer.size(),f))
        if(!take(ctx,buffer.data(),n)) { ok=false; break; }
    ok=ok&&!ferror(f);
    fclose(f);
    return ok;
}
static void retail(const char* path) {
    Input in{{},512u<<20};
    check(rom_read(path,Input::take,&in));
    auto b=view(in.bytes);
    string file(path);
    bool ds=file.substr(file.size()-4)==".nds";
    if(ds) printf("DS %.4s rev %d\n",b.p+12,b[30]);
    const Game &game=identify(b,ds);
    printf("Checking %s\n",game.title);
    random_options opts={{2,1,1,1,1,1,1,1,1,1,1},1357};
    if(game.gen==1 && game.starts.empty()) opts.value[R_STARTERS]=0;
    auto e=make_unique<Engine>(game,b,opts);
    if(ds) {
        DsData files(b,game);
        puts("Retail DS archives verified");
        e->ds(files);
    } else if(game.gen==3) e->gba();
    else e->gb();
    assert(e->changed);
    printf("In-memory result %s\n",digest({b}).c_str());
}
static void put32(View v,int p,unsigned value) {
    v.put(p,value); v.put(p+2,value>>16);
}
static Bytes narc(int count,int stride) {
    int names=28+count*8, data=names+16;
    Bytes bytes(data+count*stride);
    View v=view(bytes);
    memcpy(v.p,"NARC",4); memcpy(v.p+16,"BTAF",4); v.put(24,count);
    put32(v,20,names-16); memcpy(v.p+names,"BTNF",4); put32(v,names+4,8);
    memcpy(v.p+names+8,"GMIF",4);
    for(int i=0;i<count;i++) { put32(v,28+8*i,i*stride); put32(v,32+8*i,(i+1)*stride); }
    return bytes;
}
static void synthetic(const Game &game) {
    random_options cfg={{2,1,1,1,1,0,1,0,1,2,0},4321};
    puts(game.title); int gen=game.gen;
    Bytes rom(gen<=2?2<<20:gen==3?16<<20:512);
    auto b=view(rom);
    auto e=make_unique<Engine>(game,b,cfg);
    auto record=[](View r) { for(int i=0;i<6;i++) r[i]=30+i; };
    if(gen<3) {
        for(int i=0;i<game.classes;i++) b.put(game.trainers+2*i,0x7700);
        for(int i=0;i<(gen==1?151:251);i++) {
            if(gen==1) b[game.dex+i]=i+1;
            else b.put(game.learn+i*2,0x7000);
            record(b.sub(game.stats+i*(gen==1?28:32)+1,6));
        }
        if(gen==1) {
            b.put(game.wild[0],0x7000); b.put(game.wild[0]+2,65535);
            b[0xf000]=1; b[0xf001]=10; b[0xf002]=1;
        } else {
            for(int pos:game.wild) b[abs(pos)]=255;
            int p=game.wild[0];
            b[p]=1; b[p+5]=10; b[p+6]=1; b[p+47]=255;
        }
        e->gb();
        assert(b[gen==1?0xf001:game.wild[0]+5]==11);
        unsigned sum=0;
        for(size_t i=0;i<b.n;i++) if(i!=334&&i!=335) sum+=b[i];
        assert((sum&65535)==unsigned(b[334]*256+b[335]));
    } else if(gen==3) {
        for(int i=1;i<=411;i++) {
            record(b.sub(game.stats+i*28,6));
            put32(b,game.learn+i*4,0x08008000);
        }
        put32(b,game.wild[0]+4,0x08001000); b[4096]=1;
        put32(b,4100,0x08002000); b[8192]=10; b[8193]=20; b.put(8194,1);
        b.put(game.wild[0]+20,65535);
        e->gba();
        assert(b[8192]==11 && b[8193]==22);
    } else {
        int count=gen==5?650:494;
        auto stats=narc(count,64),learn=narc(count,8),head=narc(2,8),team=narc(2,16);
        bool pt=game.code[0]=='C';
        auto wild=narc(1,gen==5?232:pt?424:196);
        Narc personal(view(stats));
        for(int i=1;i<count;i++) record(personal[i]);
        auto row=Narc(view(wild))[0];
        row.put(gen==5||pt?8:20,1);
        row[gen==5?10:pt?4:8]=10;
        Narc(view(head))[1][3]=1;
        auto mon=Narc(view(team))[1]; mon[2]=20; mon.put(4,1);
        e->ds({view(wild),view(team),view(head),view(stats),view(learn)});
        assert(row[gen==5?10:pt?4:8]==11 && mon[2]==25 && e->valid(mon.word(4)));
    }
    assert(e->changed);
}

int main(int argc,char **argv) {
    try {
        if(argc>1) { retail(argv[1]); return 0; }
        const char *fixture="randomizer-write-test.tmp";
        Bytes first{1,2,3}, second{4,5,6};
        saveCopy(fixture,view(first));
        bool refused=false;
        try { saveCopy(fixture,view(second)); }
        catch(const char *) { refused=true; }
        Input data{{},16};
        check(rom_read(fixture,Input::take,&data));
        check(remove(fixture)==0);
        assert(refused && data.bytes==first);
        puts("Exclusive copy passed");
        assert(size(games)==18);
        for(const Game &g:games) synthetic(g);
        puts("18 synthetic game layouts passed");
        Bytes raw(32768), stored(8192);
        for(size_t i=0;i<raw.size();i++) raw[i]=i%127;
        pack(view(stored),raw);
        assert(unpack(view(stored))==raw);
        puts("BLZ round trip passed");
    } catch(const char *why) { fprintf(stderr,"%s\n",why);return 1; }
}
