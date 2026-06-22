// Standalone unit test for TextTranslation::buildVramEdits (pure logic).
// Build: clang++ -std=c++17 -I src/platform/qt -I "$(brew --prefix qt)/lib/QtCore.framework/Headers" \
//   -F "$(brew --prefix qt)/lib" src/platform/qt/test/VramEdits.t.cpp src/platform/qt/TextTranslation.cpp \
//   -framework QtCore -o /tmp/vram_test && DYLD_FRAMEWORK_PATH="$(brew --prefix qt)/lib" /tmp/vram_test
//
#include "TextTranslation.h"
#include <QByteArray>
#include <cstdio>
#include <vector>
using namespace QGBA;
static int fails=0;
#define CHECK(c) do{ if(!(c)){printf("FAIL %s (line %d)\n",#c,__LINE__);++fails;}else printf("ok %s\n",#c);}while(0)

// ASCII table: bytes a-z and space map to themselves.
static QByteArray asciiTableJson(const char* entries){
    QByteArray t="{\"table\":{\"20\":\" \"";
    for(int b=0x61;b<=0x7a;b++){ char buf[32]; snprintf(buf,sizeof(buf),",\"%02x\":\"%c\"",b,b); t+=buf; }
    t+="},\"entries\":"; t+=entries; t+="}";
    return t;
}

int main(){
    TextTranslation tt;
    CHECK(tt.loadFromData(asciiTableJson("[{\"offset\":\"0x0\",\"original\":\"green\",\"translated\":\"verde\"}]")));

    // VRAM: "green" as tile=byte-0x20, attr 0x2000, at index 100.
    std::vector<quint16> vram(0xC000, 0);
    const char* g="green"; int at=100;
    for(int k=0;k<5;k++) vram[at+k]=0x2000 | ((quint8)g[k]-0x20);

    auto edits=tt.buildVramEdits(vram.data(), vram.size());
    printf("edits=%d\n",(int)edits.size());
    CHECK(edits.size()==5);
    CHECK(edits[0].index==100);
    CHECK(edits[0].original==(quint16)(0x2000|('g'-0x20)));
    // base = (0x47)-0x67 = -0x20; 'v'=0x76 -> tile 0x56 -> entry 0x2056
    CHECK(edits[0].replacement==0x2056);
    CHECK(edits[4].replacement==(quint16)(0x2000|('e'-0x20)));

    // Non-linear VRAM: scramble -> no edits.
    std::vector<quint16> bad(0xC000,0);
    bad[at+0]=0x2010; bad[at+1]=0x2099; bad[at+2]=0x2003; bad[at+3]=0x20AA; bad[at+4]=0x2050;
    CHECK(tt.buildVramEdits(bad.data(),bad.size()).size()==0);

    // Ambiguous: two identical runs -> no edits.
    std::vector<quint16> amb(0xC000,0);
    for(int k=0;k<5;k++){ amb[100+k]=0x2000|((quint8)g[k]-0x20); amb[500+k]=0x2000|((quint8)g[k]-0x20); }
    CHECK(tt.buildVramEdits(amb.data(),amb.size()).size()==0);

    // Padding: shorter translation pads with space tile.
    TextTranslation tt2;
    tt2.loadFromData(asciiTableJson("[{\"offset\":\"0x0\",\"original\":\"green\",\"translated\":\"go\"}]"));
    auto e2=tt2.buildVramEdits(vram.data(),vram.size());
    CHECK(e2.size()==5);
    CHECK(e2[2].replacement==(quint16)0x2000); // space tile: base(-0x20)+0x20=0 -> 0x2000

    printf(fails?"\n%d FAILS\n":"\nALL PASS\n",fails);
    return fails?1:0;
}
