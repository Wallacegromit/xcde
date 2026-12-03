# xcde - CDE / HP-VUE style front panel (Motif only)

CC      ?= cc
PREFIX  ?= /usr/local
CFLAGS  ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -I/opt/local/include
CPPFLAGS += -D_DEFAULT_SOURCE
LDLIBS  = -lXm -lXt -lX11 -lm -L/opt/local/lib

OBJS = main.o config.o icons.o ewmh.o

all: xcde

xcde: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

$(OBJS): xcde.h
config.o: default_rc.h

# builtin default configuration is generated from the sample file
default_rc.h: xcderc.sample
	{ echo 'static const char default_rc[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $<; \
	  echo ';'; } > $@

install: xcde
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/share/xcde
	install -m 755 xcde $(DESTDIR)$(PREFIX)/bin/xcde
	install -m 644 xcderc.sample $(DESTDIR)$(PREFIX)/share/xcde/xcderc.sample

clean:
	rm -f xcde $(OBJS) default_rc.h

.PHONY: all install clean
