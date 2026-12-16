#ifndef RCODE_TOOL_RECORD_H
#define RCODE_TOOL_RECORD_H
#include <stdbool.h>
enum { YC_MOVIE_IDLE, YC_MOVIE_STARTING, YC_MOVIE_RUNNING, YC_MOVIE_PAUSED, YC_MOVIE_ENDING, YC_MOVIE_SAVED, YC_MOVIE_FAILED };
void yc_movie_start(void *window,const char *root,bool microphone,bool pointer,bool region,bool sound);
void yc_movie_toggle(void);
void yc_movie_stop(void);
int yc_movie_state(char *file,int cap,double *elapsed);
float yc_movie_level(void);
double yc_movie_duration(void);
void yc_movie_export(bool gif,double begin,double end,double speed,float first,float second);
int yc_movie_progress(char *file,int cap,float *progress);
bool yc_movie_discard(void);
void yc_movie_options(int fps,int dimension,unsigned window_id,int camera);
bool yc_movie_select_region(void *window,const char *hint);
void yc_movie_windows(void);
int yc_movie_window_count(void);
unsigned yc_movie_window(int index,char *title,int cap);
#endif
