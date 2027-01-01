# SPDX-License-Identifier: MIT
CC = aarch64-linux-gnu-gcc
CFLAGS = -O2 -Wall -Wextra -static

loader: loader.c
	$(CC) $(CFLAGS) -o $@ $<

.PHONY: clean
clean:
	rm -f loader
