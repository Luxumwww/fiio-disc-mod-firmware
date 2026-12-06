#include "xy.c"
static short test_points[3840][2];
int main(void){
 reset();unsigned t=1000;
 for(unsigned i=0;i<120;i++){
  feed(test_points,3840,192000,t);unsigned before=revision();tick(t);
  if(revision()!=before+1)return 42;
  tick(t+2);if(revision()!=before+1)return 43;
  t+=i&1?18:15;
 }
 return 0;
}
