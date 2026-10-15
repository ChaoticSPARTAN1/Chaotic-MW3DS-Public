#include "remote_touch.h"
#include <cassert>

int main() {
    RemoteTouch touch; int x = -1, y = -1;
    assert(touch.receive("x=319,y=239,down=1", 100));
    assert(touch.sample(101, false, true, &x, &y) && x == 319 && y == 239);
    assert(touch.receive("x=0,y=0,down=1", 200));
    assert(touch.sample(201, false, true, &x, &y) && x == 0 && y == 0);
    assert(!touch.receive("x=320,y=1,down=1", 210));
    assert(!touch.receive("x=2,y=-1,down=1", 210));
    assert(!touch.receive("x=2,y=1,down=2", 210));
    assert(!touch.receive("x=2,y=1,down=1junk", 210));
    assert(touch.receive("x=42,y=51,down=0", 250));
    assert(!touch.sample(251, false, true, &x, &y));
    assert(touch.receive("x=20,y=30,down=1", 300));
    assert(!touch.sample(1200, false, true, &x, &y));
    assert(touch.receive("x=20,y=30,down=1", 1300));
    assert(!touch.sample(1301, true, true, &x, &y));
    assert(!touch.sample(1302, false, true, &x, &y));
    assert(touch.receive("x=20,y=30,down=1", 1400));
    assert(!touch.sample(1401, false, false, &x, &y));
    puts("REMOTETOUCH PASS: LCD bounds, drag, release, timeout, physical priority, session off");
}
