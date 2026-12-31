// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside TabStrip. Match the toolbar artwork on a 16 px grid,
// snapping both sides about the same center at the native tab height.
    void tool_glyph(HDC dc,int x,strip::Tool tool,unsigned color) const {
        using strip::Tool;
        if(tool==Tool::lock) {
            glyph(dc,x,Glyph::locked,color);
            return;
        }
        const int y=height/2,em=(std::max)(16,height);
        const auto px=[em](int n){return (n*em+(n<0?-8:8))/16;};
        if(tool==Tool::more) {
            const int d=px(2);
            for(int offset:{-4,0,4}) {
                const int left=x+px(offset)-d/2,top=y-d/2;
                fill(dc,left,top,left+d,top+d,color);
            }
            return;
        }
        auto pen=CreatePen(PS_SOLID,px(1),rgb(color));
        if(!pen)return;
        auto old=SelectObject(dc,pen);
        const auto move=[&](int a,int b){MoveToEx(dc,x+px(a),y+px(b),nullptr);};
        const auto line=[&](int a,int b){LineTo(dc,x+px(a),y+px(b));};
        // LineTo excludes its end pixel on Windows. Include it on open bars.
        const auto horizontal=[&](int l,int b,int r){
            move(l,b);LineTo(dc,x+px(r)+1,y+px(b));
        };
        const auto vertical=[&](int a,int t,int b){
            move(a,t);LineTo(dc,x+px(a),y+px(b)+1);
        };
        const auto frame=[&](int l,int t,int r,int b){
            move(l,t);line(r,t);line(r,b);line(l,b);line(l,t);
        };
        const auto play=[&](){move(-1,-1);line(1,0);line(-1,1);line(-1,-1);};
        switch(tool) {
        case Tool::audio:
            vertical(-6,-1,1);vertical(-3,-3,3);vertical(0,-5,5);
            vertical(3,-2,2);vertical(6,-1,1);
            break;
        case Tool::video:
            frame(-6,-5,6,5);
            horizontal(-6,-3,6);horizontal(-6,3,6);
            for(int a:{-2,2}) {vertical(a,-5,-3);vertical(a,3,5);}
            play();
            break;
        case Tool::layout:
            frame(-5,-5,5,5);horizontal(-5,1,5);vertical(-2,-5,1);
            break;
        case Tool::create:
            move(-1,4);line(-6,4);line(-6,-4);line(5,-4);line(5,-1);
            vertical(-3,-4,4);horizontal(-6,0,-3);
            horizontal(0,2,6);vertical(3,-1,5);
            break;
        case Tool::viewer:
            frame(-6,-5,6,2);vertical(0,2,5);horizontal(-3,5,3);
            break;
        case Tool::ram:
            frame(-5,-3,5,3);
            for(int a:{-3,0,3}) {vertical(a,-5,-3);vertical(a,3,5);}
            play();
            break;
        case Tool::dock:
            move(-2,-4);line(-5,-4);line(-5,5);line(5,5);line(5,2);
            frame(0,-5,5,0);move(1,-1);line(-3,3);
            vertical(-3,0,3);horizontal(-3,3,0);
            break;
        case Tool::tabs:
            frame(-6,-2,6,5);
            move(-2,-2);line(-2,-5);line(2,-5);line(2,-2);
            horizontal(-3,1,3);horizontal(-3,3,1);
            break;
        case Tool::parent:
            move(-1,-5);line(-5,-1);line(-1,3);
            move(-5,-1);line(2,-1);line(4,0);line(5,2);line(5,5);
            break;
        case Tool::settings:
            for(int level:{-4,0,4}) {
                const int knob=level==0 ? 3 : -3;
                horizontal(-6,level,knob-1);horizontal(knob+1,level,6);
                frame(knob-1,level-1,knob+1,level+1);
            }
            break;
        case Tool::lock:
        case Tool::more:
            break;
        }
        SelectObject(dc,old);
        DeleteObject(pen);
    }
