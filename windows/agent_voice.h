#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { OH_VOICE_ON=1,OH_VOICE_TITLES=2,OH_VOICE_ATTENTION=4,OH_VOICE_TOAST=8,OH_VOICE_AUTO=16 };
#define OH_VOICE_UPDATE (WM_APP + 31)
int VoiceCommand(int argc, WCHAR** argv);
BOOL VoiceReceive(const COPYDATASTRUCT* data);
void VoiceStart(HWND owner);
void VoiceStop(void);
DWORD VoiceFlags(void);
void VoiceConfigure(DWORD flags);
void VoiceTest(void);
const WCHAR* VoiceState(void);
const WCHAR* VoiceNotifications(void);
const WCHAR* VoiceMetadata(void);
void VoiceGuide(HWND owner);
#ifdef __cplusplus
}
#endif
