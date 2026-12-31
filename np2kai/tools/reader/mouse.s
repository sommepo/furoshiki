# A small INT 33h mouse driver for the PC-98's bus mouse: position, buttons, limits, and the
# call back to the program on events. It draws no cursor. Functions 0, 3, 4, 7, 8, 0Bh, 0Ch, 10h and 11h.
#   as --32 mouse.s -o mouse.o && ld -m elf_i386 -Ttext 0x100 --oformat binary mouse.o -o MOUSE.COM
.code16
.intel_syntax noprefix

.globl _start
_start: jmp install
x: .word 320
y: .word 200
x0: .word 0
x1: .word 639
y0: .word 0
y1: .word 399
btn: .word 0
mx: .word 0
my: .word 0
mask: .word 0
hoff: .word 0
hseg: .word 0
busy: .byte 0
int33:
  sti
  cld
  push ds
  push cs
  pop ds
  cmp ax,0
  je f0
  cmp ax,3
  je f3
  cmp ax,4
  je f4
  cmp ax,0x0b
  je fb
  cmp ax,0x0c
  je fc
  cmp ax,0x10
  je f10
  cmp ax,0x11
  je f11
  cmp ax,7
  je f10
  cmp ax,8
  je f11
done: pop ds
  iret
f0: mov word ptr mask,0
  mov ax,0xffff
  mov bx,2
  jmp done
f3: mov ax,btn
  mov bx,ax
  and ax,1
  neg ax
  and bx,2
  shr bx,1
  neg bx
  mov cx,x
  mov dx,y
  jmp done
f4: cli
  mov x,cx
  mov y,dx
  sti
  jmp done
fb: cli
  mov cx,mx
  mov dx,my
  mov word ptr mx,0
  mov word ptr my,0
  sti
  jmp done
fc: cli
  mov mask,cx
  mov hoff,dx
  mov hseg,es
  sti
  jmp done
f10: mov x0,cx
  mov x1,dx
  jmp done
f11: mov y0,cx
  mov y1,dx
  jmp done

nib: # al = the latch command; returns the nibble in al, the buttons in ah
  mov dx,0x7fdd
  out dx,al
  mov dx,0x7fd9
  in al,dx
  mov ah,al
  and al,15
  ret
irq:
  pusha
  push ds
  push es
  push cs
  pop ds
  cld
  mov al,0x90
  call nib
  mov bl,al
  mov al,0xb0
  call nib
  shl al,4
  or bl,al
  mov al,0xd0
  call nib
  mov bh,al
  mov al,0xf0
  call nib
  mov cl,ah
  shl al,4
  or bh,al
  mov al,0
  mov dx,0x7fdd
  out dx,al
  mov al,0x20
  out 0x08,al
  mov al,0x0b
  out 0x08,al
  in al,0x08
  test al,al
  jnz 1f
  mov al,0x20
  out 0x00,al
1: xor si,si                # si: the events
  not cl
  xor di,di
  test cl,0x80
  jz 1f
  or di,1
1: test cl,0x20
  jz 1f
  or di,2
1: mov ax,btn
  mov btn,di
  mov dx,ax
  xor dx,di                 # what changed
  test dl,1
  jz 2f
  test di,1
  jz 1f
  or si,2
  jmp 2f
1: or si,4
2: test dl,2
  jz 2f
  test di,2
  jz 1f
  or si,8
  jmp 2f
1: or si,16
2: mov al,bl
  cbw
  mov cx,ax
  add mx,ax
  mov al,bh
  cbw
  add my,ax
  mov dx,ax
  or ax,cx
  jz 1f
  or si,1
1: add cx,x
  cmp cx,x0
  jge 1f
  mov cx,x0
1: cmp cx,x1
  jle 1f
  mov cx,x1
1: mov x,cx
  add dx,y
  cmp dx,y0
  jge 1f
  mov dx,y0
1: cmp dx,y1
  jle 1f
  mov dx,y1
1: mov y,dx
  mov ax,si
  and ax,mask
  jz out_
  cmp byte ptr busy,0
  jne out_
  mov byte ptr busy,1
  mov bx,btn
  mov si,mx
  mov di,my
  sti
  call dword ptr cs:[hoff]
  cli
  mov byte ptr cs:busy,0
out_: pop es
  pop ds
  popa
  iret
end_:
install:
  push cs
  pop ds
  mov ax,0x2533
  mov dx,offset int33
  int 0x21
  mov ax,0x2515
  mov dx,offset irq
  int 0x21
  cli
  mov dx,0x7fdf
  mov al,0x93
  out dx,al
  mov dx,0xbfdb
  mov al,1
  out dx,al
  in al,0x0a
  and al,0xdf
  out 0x0a,al
  in al,0x02
  and al,0x7f
  out 0x02,al
  mov dx,0x7fdd
  mov al,0
  out dx,al
  sti
  mov dx,(end_-_start+0x100+15)/16
  mov ax,0x3100
  int 0x21
