obj-m:= at24_cdrv.o at24_sys.o at24reg.o 

KDIR= /home/raghub/raghu/buildroot/beagle/build/linux-6.1.74

all:
	$(MAKE) -C $(KDIR) M=$(PWD)  modules
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -rf $(wildcard *.o *.ko *.mo* Mo* *.order)
	

