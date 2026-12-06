/* Presentation identity is separate from the native network audio input. */
static int direct_selected,direct_enter_pending,direct_checked;
static unsigned direct_token,direct_worker_pid,direct_command;
static unsigned direct_state_at;
static int direct_connected;
static char direct_peer_state[48]="等待手机直连";
static int native_network_page(void){return *(unsigned *)0x8e16d4==5&&*(unsigned char *)0x8e1729==12;}
static int direct_mode(void){return direct_selected&&native_network_page();}
static unsigned direct_toolbar_mode(unsigned mode){return direct_mode()?6u:mode;}
static void direct_cancel(void);
static void direct_mode_tick(unsigned);
static void direct_enter_click(void *);
void disc_bt_direct_cancel(void){direct_cancel();}
