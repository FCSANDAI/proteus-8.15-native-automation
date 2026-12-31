/*
 * Small 32-bit helper: print addresses of two Win32 loader exports so the
 * 64-bit host-side driver can pass a target-process-compatible function
 * pointer to CreateRemoteThread.
 */
#include <windows.h>
#include <stdio.h>

int main(void) {
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    HMODULE user = GetModuleHandleA("user32.dll");
    printf("kernel32=%p LoadLibraryA=%p LoadLibraryW=%p user32=%p RegisterWindowMessageW=%p\n",
           (void *)kernel,
           (void *)&LoadLibraryA,
           (void *)&LoadLibraryW,
           (void *)user,
           (void *)&RegisterWindowMessageW);
    return 0;
}
