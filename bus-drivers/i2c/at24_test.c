/*
 * Copyright (c) 2024 Techveda
 * Author: Raghu Bharadwaj
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 * 
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 * 
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */


#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include "at24_ioctl.h"

int main() {
    int fd = open("/dev/eeprom0", O_RDWR);
    if (fd < 0) {
        perror("Failed to open the device");
        return 1;
    }

    unsigned int page_offset = 1;
    if (ioctl(fd, EEPROM_IOCTL_SET_PAGE_OFFSET, &page_offset) < 0) {
        perror("Failed to set page offset");
        close(fd);
        return 1;
    }

    char read_buf[32];
    if (ioctl(fd, EEPROM_IOCTL_PAGE_READ, read_buf) < 0) {
        perror("Failed to read page");
        close(fd);
        return 1;
    }

    printf("Page data: %s\n", read_buf);

    char write_buf[32] = "hello techveda";
    if (ioctl(fd, EEPROM_IOCTL_PAGE_WRITE, write_buf) < 0) {
        perror("Failed to write page");
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}
