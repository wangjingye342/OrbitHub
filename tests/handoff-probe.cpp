// Optional local diagnostics. This executable never requests a switch.
#include "../shared/handoff.h"
#include <cstdio>
#include <cstdlib>
#include <chrono>
int main(int argc,char **argv) {
    if(argc!=4)return 2;
    const int mouseLocal=std::atoi(argv[1]),keyboardLocal=std::atoi(argv[2]),model=std::atoi(argv[3]);
    auto start=std::chrono::steady_clock::now();
    auto r=mi_handoff_run(mouseLocal,keyboardLocal,model,MI_HANDOFF_PROBE);
    auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start);
    std::printf("Read-only query. Mouse model %d, mouse host %d, K380 host %d, result %d, elapsed %lldms\n",
        model,r.mouse_host,r.keyboard_host,r.code,(long long)elapsed.count());
    return r.code;
}
