CXX?=g++
CXXFLAGS?=-O3 -Wall
RM?=rm -f

ifeq ($(PREFIX),)
	PREFIX := /usr/bin
endif

.PHONY: clean install uninstall

all: flatpaktree

flatpaktree: main.o
	$(CXX) $(CXXFLAGS) -o $@ $<

main.o: main.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	$(RM) main.o
	$(RM) flatpaktree

install: flatpaktree
	install -d $(PREFIX)/
	install -m 755 $< $(PREFIX)/

uninstall:
	$(RM) $(PREFIX)/flatpaktree
