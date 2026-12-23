#ifndef CEC_LOG_H
#define CEC_LOG_H
/* Small thread-safe line logger: <game dir>\cec_mod.log (previous session kept as cec_mod.prev.log). */
void cec_log_open(void);
void cec_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#endif
