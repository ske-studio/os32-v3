extern int test_event(int event);

int gx_flush(void) { return test_event(1); }
int gx_quiesce(void) { return test_event(2); }
int gx_screen_rebind(void) { return test_event(3); }
