INCLUDE port/fast1.ld
/* Per byte loops of the network path: SPI, copies, checksum, and the driver around them */
*swc1_spi.o(.text .text.*)
*swc1_time.o(.text .text.*)
*enc424j600if.o(.text .text.*)
*enc424j600.o(.text .text.*)
*inet_chksum.o(.text .text.*)
*libc_nano.a:*memcpy*.o(.text .text.*)
*libc_nano.a:*memset*.o(.text .text.*)
*libc_nano.a:*memmove*.o(.text .text.*)
