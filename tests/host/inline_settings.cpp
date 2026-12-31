// SPDX-License-Identifier: GPL-3.0-or-later
#include "inline_settings.hpp"
#include <cassert>
#include <iostream>
using namespace reamier::host::inline_settings;

int main() {
    static_assert(can_apply(true,true,true,true,false));
    for(unsigned mask=0; mask<32; ++mask)
        assert(can_apply(mask&1,mask&2,mask&4,mask&8,mask&16)==(mask==15));

    const Fields fields{{"Path","C:/100%/a,b|x", "file"},integer("UI scale","100",1,75,200),
                        choice("Mode","0",{"Off","On"}),{"Look",""}};
    assert(describe("Config",fields)=="Config\nPath\tC:/100%/a,b|x\tfile\nUI scale\t100\tint\t1\t75\t200\nMode\t0\tindex\tOff\tOn\nLook\t\ttext");
    auto values=decode("C:/100%/a,b|x\n75\n1\n",fields.size());
    assert(values.size()==4 && values[0]==fields[0].value && values[3].empty());
    assert(decode("abc\nx",1).empty() && decode("a",2).empty());
    assert(decode("a\tb",1).empty() && decode(std::string(4096,'x'),1).empty());
    assert(decode("a\r",1).empty() && decode("",1).size()==1);
    assert(number("1.0",0,1)==1 && number("-.25",-1,1)==-.25);
    for(auto text:{"","1abc","NaN","inf","1.1","-1","1,0","1e500"}) {
        bool rejected=false;
        try {number(text,0,1);}catch(const std::exception&){rejected=true;}
        assert(rejected);
    }

    Adjustment drag;
    float ev=2,gamma=1;
    drag.press('e',50);
    assert(!drag.move(51,false,100) && !drag.update(ev,gamma));
    assert(drag.move(51,true,100)=='e' && !drag.update(ev,gamma));
    drag.press('e',50);
    drag.move(70,false,100);
    assert(drag.update(ev,gamma) && ev==3 && gamma==1);
    assert(!drag.move(80,true,100));
    assert(drag.update(ev,gamma) && ev==3.5f && !drag.update(ev,gamma));
    drag.press('g',75);
    drag.move(-200,false,200);
    assert(drag.update(ev,gamma) && gamma==.05f);
    drag.cancel();
    assert(drag.update(ev,gamma) && gamma==1);
    drag.press('g',0);
    assert(!drag.move(200,true,200) && drag.update(ev,gamma) && gamma==2);
    drag.press('e',0);
    assert(!drag.move(20000,true,100) && drag.update(ev,gamma) && ev==24);
    std::cout<<"Inline action drafts, bounded wire and Viewer adjustments passed\n";
}
