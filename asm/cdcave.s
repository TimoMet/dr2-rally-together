.intel_syntax noprefix
# Remplacement du spotter RX par le copilote à la création des moniteurs (0x1403e8105, 8 octets déplacés)
# sh : +0x00 rx_active, +0x10 pacenotes, +0x18 &gm_global, +0x20 "AudioSpeechSpotterMonitor", +0x28 "CodriverMonitor",
#      +0x30 compteur remplacements, +0x34 compteur refus
cd:
  mov r8, qword ptr [rbp-0x49]          # instruction d'origine : nom de la définition du moniteur
  test r8, r8
  jz 9f
  movabs rax, 0x1122334455667788        # &sh (imm64 en +0x0c)
  cmp dword ptr [rax+0x10], 0
  je 9f
  cmp dword ptr [rax], 0
  je 9f
  mov rax, qword ptr [rax+0x20]
  mov r9, r8
1:
  mov r10b, byte ptr [r9]
  cmp r10b, byte ptr [rax]
  jne 9f                                # autre moniteur
  test r10b, r10b
  jz 2f
  inc r9
  inc rax
  jmp 1b
2:
  movabs rax, 0x1122334455667788        # &sh (imm64, 2e occurrence)
  mov rax, qword ptr [rax+0x18]
  mov rax, qword ptr [rax]              # gm
  test rax, rax
  jz 8f
  cmp dword ptr [rax+0x18], 1           # discipline RX
  jne 8f
  mov rax, qword ptr [rax+0x32a8]       # route
  test rax, rax
  jz 8f
  mov rax, qword ptr [rax]
  test rax, rax
  jz 8f
  mov rax, qword ptr [rax+0x88]
  test rax, rax
  jz 8f
  mov rax, qword ptr [rax]
  test rax, rax
  jz 8f
  cmp dword ptr [rax+8], 2              # 2 = point à point (spéciale), 1 = circuit
  jne 8f
  movabs rax, 0x1122334455667788        # &sh (3e occurrence)
  mov r8, qword ptr [rax+0x28]          # "CodriverMonitor"
  lock inc dword ptr [rax+0x30]
  jmp 9f
8:
  movabs rax, 0x1122334455667788        # &sh (4e occurrence)
  lock inc dword ptr [rax+0x34]
9:
  lea rdx, [rbp-0x31]                   # 2e instruction d'origine
  .byte 0xe9
  .long 0
