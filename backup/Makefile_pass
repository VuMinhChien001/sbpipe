obj-m += sbpipe.o

KDIR := /home/chien01/kernel-work/linux-7.0.14
PWD := $(shell pwd)
CC := gcc-13

.PHONY: all clean

all:
	$(MAKE) -C $(KDIR) M=$(PWD) CC=$(CC) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
