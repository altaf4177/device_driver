#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "dmabuf_example.h"

int main(void)
{
    /* Open the exporter device */
    int exporter_fd = open("/dev/exporter", O_RDWR);
    if (exporter_fd < 0) {
        perror("Failed to open /dev/exporter");
        return 1;
    }

    /* Get the DMA-BUF fd from the exporter */
    int dmabuf_fd = ioctl(exporter_fd, EXPORTER_IOC_GET_DMABUF, 0);
    if (dmabuf_fd < 0) {
        perror("Failed to get DMA-BUF fd from exporter");
        close(exporter_fd);
        return 1;
    }
    printf("Received DMA-BUF fd: %d\n", dmabuf_fd);

    /* Open the importer device */
    int importer_fd = open("/dev/importer", O_RDWR);
    if (importer_fd < 0) {
        perror("Failed to open /dev/importer");
        close(dmabuf_fd);
        close(exporter_fd);
        return 1;
    }

    /* Pass the DMA-BUF fd to the importer */
    int ret = ioctl(importer_fd, IMPORTER_IOC_SET_DMABUF, dmabuf_fd);
    if (ret < 0) {
        perror("Failed to set DMA-BUF in importer");
    } else {
        printf("Successfully passed DMA-BUF to importer\n");
    }

    /* Cleanup */
    close(importer_fd);
    close(dmabuf_fd);
    close(exporter_fd);
    return ret < 0 ? 1 : 0;
}
