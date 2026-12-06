#ifndef DISC_USB_MODE_POLICY_H
#define DISC_USB_MODE_POLICY_H
static inline int usb_ui_mode_supported(unsigned mode,int direct){return mode==0||mode==3||(mode==5&&direct);}
static inline int usb_player_network_mode(int mode,unsigned input){return mode==5&&input==12;}
static inline int usb_player_output_mode(int mode,unsigned input){return mode==1||mode==2||usb_player_network_mode(mode,input);}
static inline int usb_player_owned_mode(int mode,unsigned input){return mode==1||(mode==2&&input==6)||usb_player_network_mode(mode,input);}
#endif
