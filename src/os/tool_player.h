#ifndef RCODE_TOOL_PLAYER_H
#define RCODE_TOOL_PLAYER_H
#include <stdbool.h>

enum { YC_FILM_FRAMES=10, YC_FILM_PEAKS=160 };
typedef struct {
    int width,height,tracks;
    unsigned long long bytes;
    float peaks[YC_FILM_PEAKS];
    bool loaded;
} yc_film;
void yc_player_open(const char *path,double duration,yc_film *info);
void yc_player_close(void);
void yc_player_gain(float first,float second);
#ifdef __OBJC__
@class AVAudioMix,NSArray;
AVAudioMix *yc_track_mix(NSArray *tracks,float first,float second);
#endif
double yc_player_time(bool *playing);
void yc_player_move(double time,double until,double speed);
const void *yc_player_pixels(int index,int *width,int *height);
int yc_player_save(const char *path,const char *name);
bool yc_player_copy(const char *path);
#endif
