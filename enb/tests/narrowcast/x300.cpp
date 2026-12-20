#include "../../targets/ARCH/USRP/USERSPACE/LIB/x300_rx.hpp"
#include <cassert>
#include <algorithm>

struct clock_stub {
    static int elapsed;
    static std::chrono::microseconds now() { return std::chrono::microseconds(elapsed); }
};
int clock_stub::elapsed;
struct metadata {
    enum { ERROR_CODE_NONE = 0 };
    int error_code;
    bool has_time_spec;
    struct stamp { int64_t tick; int64_t to_ticks(double) { return tick; } } time_spec;
};
struct stream {
    int first, gap, error, delay, calls;
    bool timestamp;
    int recv(const std::vector<void *> &dst, int n, metadata &md, double timeout) {
        assert(timeout > 0 && (calls == 0 || timeout <= .001));
        md.time_spec.tick = 7000000000LL + (calls ? first+gap : 0);
        md.has_time_spec = timestamp;
        md.error_code = error;
        const int count = calls ? n : first;
        assert(count <= n && calls < 2);
        for (unsigned i=0; i<dst.size(); ++i)
            std::fill_n(static_cast<int32_t *>(dst[i]), count, 1 + calls + 10*i);
        clock_stub::elapsed += delay;
        ++calls;
        return count;
    }
    int recv(void *dst, int n, metadata &md, double timeout) {
        return recv(std::vector<void *>{dst},n,md,timeout);
    }
};
void check(int channels, int first, int gap, int error, int delay, bool timestamp, bool ok, int calls) {
    int32_t a[7681]={}, b[7681]={};
    void *dst[]={a,b};
    metadata md={};
    stream s={first,gap,error,delay,0,timestamp};
    auto block=oai::read_x300<stream,metadata,clock_stub>(s,md,dst,channels,7680,7680000);
    assert((block.error==nullptr)==ok && s.calls==calls);
    assert(block.count==(calls==1 ? first : 7680));
    if(ok) {
        assert(block.first_tick==7000000000LL);
        for(int i=0;i<7680;++i) {
            assert(a[i]==1+(i>=first));
            if(channels==2) assert(b[i]==11+(i>=first));
        }
    }
    assert(a[7680]==0 && b[7680]==0);
}
int main(){
    for(int ch : {1,2}) {
        for(int n : {3332,2800,3036,6376,3536})
            check(ch,n,0,0,50,true,true,2);
        check(ch,7680,0,0,50,true,true,1);
        check(ch,3332,1,0,50,true,false,2);
        check(ch,3332,-1,0,50,true,false,2);
        check(ch,3332,0,1,50,true,false,1);
        check(ch,3332,0,0,1000,true,false,1);
        check(ch,3332,0,0,50,false,false,1);
        check(ch,0,0,0,50,true,false,1);
    }
}
