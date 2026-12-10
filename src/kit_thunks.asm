; Entry points the game's code jumps to (through 14-byte jumps placed next to the game, see kit.cpp).
; They save what the game may still use, call the C++ side and go back to the game.
; Built with ml64 (MASM) together with kit.cpp.

EXTERN KitPickBox:PROC          ; const char* (const GStr* cls, const GStr* name, void* carrier, uint64_t* len)
EXTERN KitBoxPrefix:PROC        ; uint64_t (const char* rowName): the box's 8-character name prefix, 0 if no loose box
EXTERN KitGauge:PROC            ; void (): the HT75 gauge (kit_water.cpp)
EXTERN KitBeforeOrder:PROC      ; uint32_t (site, const char* row, uint32_t flags): the flags to order with (kit_bring.cpp)
EXTERN KitOrderSpecial:PROC     ; int (site, const char* row): 1 when a loose box or a mod's trailer was spawned (kit.cpp)
EXTERN KitSpawnLooseBox:PROC    ; void (site, const char* row): a loose box next to you (kit_bring.cpp)
EXTERN KitBringFrame:PROC       ; void (site): once a frame (kit_bring.cpp)
EXTERN KitTrailerIndex:PROC     ; int (const GStr* name, shared_ptr<spec>* tractor, int index) (kit_models.cpp)
EXTERN KitTractorDraw:PROC
EXTERN KitVoice:PROC           ; void (engine sound record, audio) (kit_models.cpp)
EXTERN KitSynthPre:PROC        ; void (engine sound record) (kit_models.cpp)
EXTERN KitSynthPost:PROC       ; void () (kit_models.cpp)
EXTERN KitItemSpy:PROC          ; void (object, item): the draw-item routine's entry (kit_models.cpp)
EXTERN KitSpawnerFrame:PROC    ; void (site): the spawner sheet (kit_spawner.cpp)
EXTERN KitHudLate:PROC         ; void (site): the same when the debug overlay call was skipped (kit_spawner.cpp)
EXTERN g_modMouse:BYTE          ; a code mod's window has the mouse (ml_api.cpp)
EXTERN g_spawnerOpen:BYTE       ; the spawner sheet is out (kit_spawner.cpp)
EXTERN g_kitOrderEntry:QWORD    ; the kit menu's order() (kit_spawner.cpp)
EXTERN KitPreStep:PROC         ; void (physics system): physics_step, just before Jolt steps (kit_models.cpp)
EXTERN KitHudRows:PROC         ; void (HUD lambda captures): machine_panel (kit_models.cpp)

PUBLIC KitTipThunk, KitOrderThunk, KitHudThunk, KitTrailerThunk, KitTractorDrawThunk, KitHudRowsThunk
PUBLIC g_kitVecFree, KitVoiceThunk, g_kitVoiceNext, KitSynthThunk, g_kitSynthNext, KitMouseThunk, g_kitMouseNext
PUBLIC KitCallOrder, KitStepThunk, g_kitStepNext, KitItemSpyThunk, g_kitItemOrig
PUBLIC g_kitTipBack, g_kitOrderBack, g_kitHudNext, g_kitLooseFlag, g_kitTrailerBack
PUBLIC KitHudLateThunk, g_kitLateNext
PUBLIC KitHudThunkR15, KitHudLateThunkR15, KitMouseThunkBl, KitLightSprings, g_kitLightSprings
PUBLIC KitHudThunkRdi, KitHudLateThunkRdi, KitHudThunkR12, KitHudLateThunkR12

.data
g_kitTipBack    dq 0            ; the game's box spawner, after the 7 bytes the jump replaced
g_kitOrderBack  dq 0            ; the F6 menu's order(), after its loose-box check
g_kitHudNext    dq 0            ; what the main loop's HUD call called before (the kit's menu hook)
g_kitLateNext   dq 0            ; the main loop's call after the HUD (0xCC1800), made with the debug overlay on or off
g_kitLightSprings dq 0        ; the game's springs (light hooks)
g_kitLooseFlag  dq 0            ; address of the byte set while an F6 loose box is spawned
g_kitTrailerBack dq 0           ; the trailer's init 0x400790
g_kitStepNext   dq 0            ; PhysicsSystem::Update 0x1745780
g_kitItemOrig   dq 0            ; the draw-item routine's body, moved to the stub page

.code
; Jumped to from the box spawner (not called): rbx = the box's class (std::string), rbp = its instance name
; (std::string), [rsp+0A40h] = the machine carrying it. Must leave r13 = the file name's length and
; rax = the file name (the two instructions it replaces), every other register as it found it.
KitTipThunk PROC
    mov     r13, qword ptr [rbx+8]
    mov     rax, qword ptr [rbx]
    push    rcx
    push    rdx
    push    r8
    push    r9
    push    r10
    push    r11
    sub     rsp, 0A0h               ; 0x20 home + 0x60 xmm0-5 + 0x10 for len + 0x10 for rax/r13
    movdqu  xmmword ptr [rsp+20h], xmm0
    movdqu  xmmword ptr [rsp+30h], xmm1
    movdqu  xmmword ptr [rsp+40h], xmm2
    movdqu  xmmword ptr [rsp+50h], xmm3
    movdqu  xmmword ptr [rsp+60h], xmm4
    movdqu  xmmword ptr [rsp+70h], xmm5
    mov     qword ptr [rsp+88h], rax
    mov     qword ptr [rsp+90h], r13
    mov     rcx, rbx
    mov     rdx, rbp
    mov     r8, qword ptr [rsp+0A40h+30h+0A0h]
    lea     r9, [rsp+80h]
    call    KitPickBox
    test    rax, rax
    jz      keep
    mov     r13, qword ptr [rsp+80h]
    jmp     done
keep:
    mov     rax, qword ptr [rsp+88h]
    mov     r13, qword ptr [rsp+90h]
done:
    movdqu  xmm0, xmmword ptr [rsp+20h]
    movdqu  xmm1, xmmword ptr [rsp+30h]
    movdqu  xmm2, xmmword ptr [rsp+40h]
    movdqu  xmm3, xmmword ptr [rsp+50h]
    movdqu  xmm4, xmmword ptr [rsp+60h]
    movdqu  xmm5, xmmword ptr [rsp+70h]
    add     rsp, 0A0h
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    jmp     qword ptr [g_kitTipBack]
KitTipThunk ENDP

; Jumped to from the start of the F6 menu's order(rcx = catalog row, edx = flags), called by the menu
; (rbx = the site). A loose box row is spawned by KitSpawnLooseBox (kit_bring.cpp) instead; any other row goes
; on into order() with the flags KitBeforeOrder gives (kit_bring.cpp: a "Bring to me" while seated goes to the
; station first).
KitOrderThunk PROC
    push    rcx
    push    rdx
    sub     rsp, 28h                ; rsp was 8 off 16 (called by the menu): 16-aligned here
    mov     rdx, qword ptr [rcx]    ; the row's name
    mov     rcx, rbx                ; the site
    call    KitOrderSpecial         ; a loose box or a mod's trailer: spawned there (returns 1)
    add     rsp, 28h
    pop     rdx
    pop     rcx
    test    eax, eax
    jz      notbox
    ret
notbox:
    push    rcx
    sub     rsp, 20h
    mov     r8d, edx
    mov     rdx, qword ptr [rcx]
    mov     rcx, rbx
    call    KitBeforeOrder
    add     rsp, 20h
    pop     rcx
    mov     edx, eax
    jmp     qword ptr [g_kitOrderBack]
KitOrderThunk ENDP

; Called instead of the main loop's call of the debug HUD (5 arguments, the fifth on the stack; rbx = the site):
; runs what was called there before (the kit's F6 menu, which calls the HUD), then draws the HT75 gauge in the
; same ImGui frame and lets kit_bring.cpp finish a delivery made while seated.
KitHudThunk PROC
    sub     rsp, 48h
    mov     rax, qword ptr [rsp+48h+28h]
    mov     qword ptr [rsp+20h], rax
    call    qword ptr [g_kitHudNext]
    mov     qword ptr [rsp+38h], rax
    call    KitGauge
    mov     rcx, rbx
    call    KitBringFrame
    mov     rcx, rbx
    call    KitSpawnerFrame
    mov     rax, qword ptr [rsp+38h]
    add     rsp, 48h
    ret
KitHudThunk ENDP

; Called instead of the main loop's call of 0xCC1800 (rcx, rdx; rbx = the site), which runs whether the game's debug
; overlay is on or off (the HUD call above is skipped while it is off): the call, then KitHudLate draws the loader's
; sheets and slips if KitHudThunk did not already this frame.
KitHudLateThunk PROC
    sub     rsp, 38h
    call    qword ptr [g_kitLateNext]
    mov     qword ptr [rsp+28h], rax
    mov     rcx, rbx
    call    KitHudLate
    mov     rax, qword ptr [rsp+28h]
    add     rsp, 38h
    ret
KitHudLateThunk ENDP

; Called instead of the trailer factory's call of the trailer's init 0x400790 (0xED8868): rcx machine, rdx site+0x4870,
; r8 = &shared_ptr of the stock tractor spec, r9d = the index of the trailer spec the factory picked, the 5th and 6th
; arguments on the stack. KitTrailerIndex may pick another index (a mod's own trailer spec) for the machine's name, which
; the factory keeps at its rsp+0x6C0 (= this thunk's rsp+8+0x6C0 on entry). Then on into the init with the stack as
; the factory left it.
KitTrailerThunk PROC
    push    rcx
    push    rdx
    push    r8
    push    r9
    sub     rsp, 28h
    mov     rcx, qword ptr [rsp+48h+8+6C0h]
    mov     rdx, r8
    mov     r8d, r9d
    call    KitTrailerIndex
    add     rsp, 28h
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    cmp     eax, r9d
    je      sameSpec
    ; the factory loads the model from the spec it picked (r15 = trailers + idx * 250h, 0xED8883) after the init:
    ; point r15 at the mod's spec too, so the trailer gets its own mesh (r15 is callee-saved through the init)
    mov     r10, qword ptr [r8]
    mov     r10, qword ptr [r10+8E0h]
    mov     r11d, eax
    imul    r11, r11, 250h
    lea     r15, [r10+r11]
sameSpec:
    mov     r9d, eax
    jmp     qword ptr [g_kitTrailerBack]
KitTrailerThunk ENDP

; Called instead of the tractor draw's call of the draw-item routine 0x2AF920 (0x3D967F): KitTractorDraw gets the
; draw's own rsp as a 5th argument (its part transforms are at [rsp+150h]) and calls 0x2AF920 itself.
KitTractorDrawThunk PROC
    sub     rsp, 38h
    lea     rax, [rsp+38h+8]
    mov     qword ptr [rsp+20h], rax
    call    KitTractorDraw
    add     rsp, 38h
    ret
KitTractorDrawThunk ENDP

.data
g_kitVecFree    dq 0            ; the HUD's hint vector free, 0x127F3A0
g_kitVoiceNext  dq 0            ; the audio's tools lookup 0xA278F0
g_kitSynthNext  dq 0            ; the engine synth 0xA3B4E0
g_kitMouseNext  dq 0            ; the kit's mouse code (X + O_MOUSE)

.code
; Called (instead of 0x127F3A0) by the machine panel after its DIFF row, rcx = the hint vector to free; rbx = the
; HUD lambda's captures. Adds the end-dump's rows (KitHudRows), then frees the vector as the game meant to.
KitHudRowsThunk PROC
    push    rcx
    sub     rsp, 20h
    mov     rcx, rbx
    call    KitHudRows
    add     rsp, 20h
    pop     rcx
    jmp     qword ptr [g_kitVecFree]
KitHudRowsThunk ENDP

; Called instead of 0xA321A0's call of 0xA278F0 (0xA32351; rcx = the audio, rdx = the engine's name), just after that
; routine set the voice of a machine's engine sound record: rbx = the record, rsi = the audio (both kept by the game
; across the call). The call first, then KitVoice (a mod row's own voice); rax as the call returned it.
KitVoiceThunk PROC
    sub     rsp, 38h
    call    qword ptr [g_kitVoiceNext]
    mov     qword ptr [rsp+28h], rax
    mov     rcx, rbx
    mov     rdx, rsi
    call    KitVoice
    mov     rax, qword ptr [rsp+28h]
    add     rsp, 38h
    ret
KitVoiceThunk ENDP

; Called instead of the audio's calls of its engine synth 0xA3B4E0(rcx = the audio, rdx = an engine sound record),
; which returns a float: KitSynthPre(record) first (a mod row's tuning), the synth, then KitSynthPost (put
; back). Argument registers and xmm0-3 reach the synth as they came; xmm0 and rax go back as the synth left them.
KitSynthThunk PROC
    push    rcx
    push    rdx
    push    r8
    push    r9
    sub     rsp, 68h
    movdqu  xmmword ptr [rsp+20h], xmm0
    movdqu  xmmword ptr [rsp+30h], xmm1
    movdqu  xmmword ptr [rsp+40h], xmm2
    movdqu  xmmword ptr [rsp+50h], xmm3
    mov     rcx, rdx
    call    KitSynthPre
    movdqu  xmm0, xmmword ptr [rsp+20h]
    movdqu  xmm1, xmmword ptr [rsp+30h]
    movdqu  xmm2, xmmword ptr [rsp+40h]
    movdqu  xmm3, xmmword ptr [rsp+50h]
    mov     r9, qword ptr [rsp+68h]
    mov     r8, qword ptr [rsp+70h]
    mov     rdx, qword ptr [rsp+78h]
    mov     rcx, qword ptr [rsp+80h]
    call    qword ptr [g_kitSynthNext]
    movdqu  xmmword ptr [rsp+20h], xmm0
    mov     qword ptr [rsp+30h], rax
    call    KitSynthPost
    movdqu  xmm0, xmmword ptr [rsp+20h]
    mov     rax, qword ptr [rsp+30h]
    add     rsp, 68h
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    ret
KitSynthThunk ENDP
; Jumped to from the game's mouse-capture check (0x7B1000, sil = 1 when the game wants the mouse for the camera):
; while the spawner or a code mod's window has it the mouse is the UI's (sil = 0), then on to the kit's own check (F6 menu).
KitMouseThunk PROC
    cmp     byte ptr [g_modMouse], 0
    jne     free
    cmp     byte ptr [g_spawnerOpen], 0
    je      @F
free:
    xor     esi, esi
@@:
    jmp     qword ptr [g_kitMouseNext]
KitMouseThunk ENDP

; KitCallOrder(rcx = site, rdx = catalog row, r8d = flags): the kit menu's order() as the menu calls it (rbx = the site)
KitCallOrder PROC
    push    rbx
    sub     rsp, 20h
    mov     rbx, rcx
    mov     rcx, rdx
    mov     edx, r8d
    call    qword ptr [g_kitOrderEntry]
    add     rsp, 20h
    pop     rbx
    ret
KitCallOrder ENDP
; Called instead of the site step's call of PhysicsSystem::Update (0x3065E8: rcx = the physics system, xmm1 = dt,
; r8d = collision steps, r9 = temp allocator, [rsp+28h] = job system): KitPreStep(physics) first, then on to Update
; with every argument as it came (the stack is as the call left it when the jump goes).
KitStepThunk PROC
    push    rcx
    push    rdx
    push    r8
    push    r9
    sub     rsp, 48h
    movdqu  xmmword ptr [rsp+30h], xmm1
    call    KitPreStep
    movdqu  xmm1, xmmword ptr [rsp+30h]
    add     rsp, 48h
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    jmp     qword ptr [g_kitStepNext]
KitStepThunk ENDP
; KitItemSpyThunk: the draw-item routine's entry 0x2BB3C0 (rcx = object, rdx = item, r8d = mode). Everything the
; routine and its callers may count on is kept (all volatile registers and xmm0-5), KitItemSpy(rcx, rdx) looks, then
; the routine's own body (on the stub page) runs and returns to the caller.
KitItemSpyThunk PROC
    push    rax
    push    rcx
    push    rdx
    push    r8
    push    r9
    push    r10
    push    r11
    sub     rsp, 80h
    movdqu  xmmword ptr [rsp+20h], xmm0
    movdqu  xmmword ptr [rsp+30h], xmm1
    movdqu  xmmword ptr [rsp+40h], xmm2
    movdqu  xmmword ptr [rsp+50h], xmm3
    movdqu  xmmword ptr [rsp+60h], xmm4
    movdqu  xmmword ptr [rsp+70h], xmm5
    call    KitItemSpy
    movdqu  xmm0, xmmword ptr [rsp+20h]
    movdqu  xmm1, xmmword ptr [rsp+30h]
    movdqu  xmm2, xmmword ptr [rsp+40h]
    movdqu  xmm3, xmmword ptr [rsp+50h]
    movdqu  xmm4, xmmword ptr [rsp+60h]
    movdqu  xmm5, xmmword ptr [rsp+70h]
    add     rsp, 80h
    pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rdx
    pop     rcx
    pop     rax
    jmp     qword ptr [g_kitItemOrig]
KitItemSpyThunk ENDP


; ---- the light hooks (game d688fe6ae923 and later, kit.cpp PatchLight): the main loop keeps the site in r15 there,
; and the mouse flag in bl (it was rbx and sil). Same work as the thunks above.
EXTERN KitLightTick:PROC        ; void (site): code mods' tick (kit.cpp)
KitHudThunkR15 PROC
    sub     rsp, 48h
    mov     rax, qword ptr [rsp+48h+28h]
    mov     qword ptr [rsp+20h], rax
    call    qword ptr [g_kitHudNext]
    mov     qword ptr [rsp+38h], rax
    mov     rcx, r15
    call    KitSpawnerFrame
    mov     rax, qword ptr [rsp+38h]
    add     rsp, 48h
    ret
KitHudThunkR15 ENDP

KitHudLateThunkR15 PROC
    sub     rsp, 38h
    call    qword ptr [g_kitLateNext]
    mov     qword ptr [rsp+28h], rax
    mov     rcx, r15
    call    KitHudLate
    mov     rax, qword ptr [rsp+28h]
    add     rsp, 38h
    ret
KitHudLateThunkR15 ENDP

; game 6567e33bb70c: the main loop keeps the site in rdi
KitHudThunkRdi PROC
    sub     rsp, 48h
    mov     rax, qword ptr [rsp+48h+28h]
    mov     qword ptr [rsp+20h], rax
    call    qword ptr [g_kitHudNext]
    mov     qword ptr [rsp+38h], rax
    mov     rcx, rdi
    call    KitSpawnerFrame
    mov     rax, qword ptr [rsp+38h]
    add     rsp, 48h
    ret
KitHudThunkRdi ENDP

KitHudLateThunkRdi PROC
    sub     rsp, 38h
    call    qword ptr [g_kitLateNext]
    mov     qword ptr [rsp+28h], rax
    mov     rcx, rdi
    call    KitHudLate
    mov     rax, qword ptr [rsp+28h]
    add     rsp, 38h
    ret
KitHudLateThunkRdi ENDP

; 5c25db8fe242 keeps the site in r12
KitHudThunkR12 PROC
    sub     rsp, 48h
    mov     rax, qword ptr [rsp+48h+28h]
    mov     qword ptr [rsp+20h], rax
    call    qword ptr [g_kitHudNext]
    mov     qword ptr [rsp+38h], rax
    mov     rcx, r12
    call    KitSpawnerFrame
    mov     rax, qword ptr [rsp+38h]
    add     rsp, 48h
    ret
KitHudThunkR12 ENDP

KitHudLateThunkR12 PROC
    sub     rsp, 38h
    call    qword ptr [g_kitLateNext]
    mov     qword ptr [rsp+28h], rax
    mov     rcx, r12
    call    KitHudLate
    mov     rax, qword ptr [rsp+28h]
    add     rsp, 38h
    ret
KitHudLateThunkR12 ENDP

; staging (light) hook: bl = 0 frees the mouse for the UI while a code mod's window or the spawner sheet is out
KitMouseThunkBl PROC
    cmp     byte ptr [g_modMouse], 0
    jne     freebl
    cmp     byte ptr [g_spawnerOpen], 0
    je      @F
freebl:
    mov     bl, 0
@@:
    jmp     qword ptr [g_kitMouseNext]
KitMouseThunkBl ENDP

; the springs' calls (rcx = site): the game's springs, then the code mods' tick
KitLightSprings PROC
    push    rcx
    sub     rsp, 20h
    call    qword ptr [g_kitLightSprings]
    mov     rcx, qword ptr [rsp+20h]
    call    KitLightTick
    add     rsp, 28h
    ret
KitLightSprings ENDP

END
