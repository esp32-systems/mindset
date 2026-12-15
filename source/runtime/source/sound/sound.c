// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      sound.c
//      Purpose :   Sound output for the runtime, using SDL 3 : the sound source, with the
//                  beep and samples over it, played through an SDL audio stream in stereo.
//      Date :      11th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <runtime.h>

#define RUNTIME_SAMPLE_RATE (48000)                                                 // As the board.

static SDL_AudioStream *audioStream = NULL;
static volatile SNDSOURCEFUNCTION soundSource = NULL;
static volatile bool muted = false;

/**
 * @brief      Called by SDL (on its audio thread) when it wants more samples.
 *
 * @param      userdata          unused
 * @param      stream            The stream to fill
 * @param[in]  additionalAmount  Bytes wanted now
 * @param[in]  totalAmount       unused
 */
static void SDLCALL _SOUNDCallback(void *userdata,SDL_AudioStream *stream,int additionalAmount,int totalAmount) {
    int16_t buffer[512*2];                                                          // Left and right, interleaved
    int samples = additionalAmount / (2 * sizeof(int16_t));
    while (samples > 0) {
        int count = samples < 512 ? samples : 512;
        SNDSOURCEFUNCTION source = soundSource;
        if (source != NULL && !muted) {
            source(buffer,count);
        } else {
            memset(buffer,0,count * 2 * sizeof(int16_t));
        }
        for (int i = 0;i < count;i++) {
            _SNDSampleMix(&buffer[i*2],&buffer[i*2+1]);                             // Any samples and beep, over it.
            _SNDBeepMix(&buffer[i*2],&buffer[i*2+1]);
        }
        SDL_PutAudioStreamData(stream,buffer,count * 2 * sizeof(int16_t));
        samples -= count;
    }
}

/**
 * @brief      Open the sound device (paused)
 */
void SOUNDOpen(void) {
    SDL_AudioSpec spec;
    SDL_zero(spec);
    spec.format = SDL_AUDIO_S16;                                                    // 16 bit stereo, SDL converts it for the device.
    spec.channels = 2;
    spec.freq = RUNTIME_SAMPLE_RATE;
    audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,_SOUNDCallback,NULL);
    if (audioStream == NULL) {
        printf("Failed to open audio: %s\n",SDL_GetError());                        // Carry on without sound.
    }
}

/**
 * @brief      Close the sound device
 */
void SOUNDClose(void) {
    if (audioStream != NULL) SDL_DestroyAudioStream(audioStream);
    audioStream = NULL;
}

/**
 * @brief      Start playing audio
 */
void SOUNDPlay(void) {
    if (audioStream != NULL) SDL_ResumeAudioStreamDevice(audioStream);
}

/**
 * @brief      Stop playing audio
 */
void SOUNDStop(void) {
    if (audioStream != NULL) SDL_PauseAudioStreamDevice(audioStream);
}

/**
 * @brief      Get the sample rate
 *
 * @return     Sample rate in Hz
 */
int SNDGetSampleFrequency(void) {
    return RUNTIME_SAMPLE_RATE;
}

/**
 * @brief      Initialise the sound system : SYSOpen() has opened the device.
 */
void SNDInitialise(void) {
}

/**
 * @brief      Set what is played.
 *
 * @param[in]  source  The sound source, or NULL for silence.
 */
void SNDSetSource(SNDSOURCEFUNCTION source) {
    soundSource = source;
}

/**
 * @brief      Mute the sound, not calling the source, or start it again.
 *
 * @param[in]  mute  true to mute
 */
void SNDMute(bool mute) {
    muted = mute;
}

/**
 * @brief      Set the output volume.
 *
 * @param[in]  volume  0 (silent) to 100
 */
void SNDSetVolume(int volume) {
    if (audioStream != NULL) SDL_SetAudioStreamGain(audioStream,(volume < 0 ? 0 : (volume > 100 ? 100 : volume)) / 100.0f);
}
