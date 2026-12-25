#include <stdint.h>
int op1_key_up(int k){return 1;}
int sb_is_open(int k){return 0;}
int op1_input_tuner_active(void){return 0;}
void *op1_alloc(uint32_t size){return 0;}
int host_y_open(const char *p,int f,int m){return -1;}
int host_y_close(int fd){return -1;}
int host_y_read(int fd,void *p,int n){return -1;}
int32_t host_y_lseek(int fd,int32_t off,int w){return -1;}
void *host_opendir(const char *p){return 0;}
void *host_readdir(void *d){return 0;}
void host_closedir(void *d){}
