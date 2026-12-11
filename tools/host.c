#include "host_runtime.h"
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <string.h>
static void guide(FILE *f)
{
    fputs("Usage: jaggywar-host <guest.jgd>\nLeft/Right — move\nA — start/restart\nP — pause/resume\nR — reset machine\nEscape/window close — quit\n",f);
}
int main(int argc,char **argv)
{
    jw_host_options options={0}; jw_host_report report={0}; jw_host_error error={0};
    if(argc==2&&!strcmp(argv[1],"--help")){guide(stdout);return 0;}
    if(argc==2&&!strcmp(argv[1],"--version")){
        int runtime=SDL_GetVersion();
        printf("Jaggywar 0.0.0 · experimental API 2 profile 2 · compiled SDL3 %d.%d.%d · runtime SDL3 %d.%d.%d\n",SDL_MAJOR_VERSION,SDL_MINOR_VERSION,SDL_MICRO_VERSION,SDL_VERSIONNUM_MAJOR(runtime),SDL_VERSIONNUM_MINOR(runtime),SDL_VERSIONNUM_MICRO(runtime));return 0;
    }
#ifdef JW_HOST_TEST_HOOKS
    if(argc==3&&!strcmp(argv[1],"--verify-window"))return jw_host_verify_window(argv[2]);
#endif
    if(argc!=2||argv[1][0]=='-'){guide(stderr);return 2;}
    guide(stderr);options.guest_path=argv[1];
    if(jw_host_run(&options,&report,&error)){
        fprintf(stderr,"Jaggywar: %s failed: %s",error.stage,error.detail);
        if(!strcmp(error.stage,"content read"))fprintf(stderr," (%s)",options.guest_path);
        fprintf(stderr,". Next: %s.\n",error.recovery);jw_host_error_dispose(&error);return 1;
    }
    return 0;
}
