/* audio_output.h: how the audio helper's platform build plays its mix and confines its decoder. */
#ifndef NS_AUDIO_OUTPUT_H
#define NS_AUDIO_OUTPUT_H

#define NS_AUDIO_DEFAULT_RATE 44100

void ns_audio_mix(float *out, int nframes);
void ns_audio_set_metadata(void);
int  ns_audio_rate_followable(int rate);

int  ns_audio_output_init(int rate);
int  ns_audio_output_set_rate(int rate);
double ns_audio_output_delay(void);
void ns_audio_decoder_init(const char *tmp_dir);
void ns_audio_output_lock(void);
void ns_audio_output_unlock(void);
void ns_audio_output_stop(void);

#endif
