// SPDX-License-Identifier: GPL-2.0

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/errno.h>
#include <linux/string.h>

#define DEVICE_NAME       "sbpipe"
#define NODE_NAME0        "sbpipe0"
#define NODE_NAME1        "sbpipe1"

#define DEVICE_COUNT      2
#define ATOMIC_WRITE_MAX  64

/* Dung luong ring buffer, co the thay doi khi nap module */
static unsigned int capacity = 4096;

module_param(capacity, uint, 0444);
MODULE_PARM_DESC(capacity, "Ring buffer capacity in bytes");

/* Cau truc cua moi thiet bi */
struct sbpipe_device {
    struct cdev cdev;
    dev_t devt;

    char *buffer;
    size_t capacity;

    size_t head;
    size_t tail;
    size_t count;

    spinlock_t lock;

    struct mutex read_mutex;
    struct mutex write_mutex;

    wait_queue_head_t read_queue;
    wait_queue_head_t write_queue;

    unsigned int readers;
    unsigned int writers;
};

static struct sbpipe_device devices[DEVICE_COUNT];
static struct class *sbpipe_class;

/* =========================================================
 * CAC HAM HO TRO RING BUFFER
 * Cac ham nay phai duoc goi khi dang giu dev->lock.
 * ========================================================= */

static void ring_copy_in(struct sbpipe_device *dev,
                         const char *src, size_t len)
{
    size_t first;

    first = min(len, dev->capacity - dev->tail);

    memcpy(dev->buffer + dev->tail, src, first);

    if (len > first)
        memcpy(dev->buffer, src + first, len - first);

    dev->tail = (dev->tail + len) % dev->capacity;
    dev->count += len;
}

static void ring_copy_out(struct sbpipe_device *dev,
                          char *dst, size_t len)
{
    size_t first;

    first = min(len, dev->capacity - dev->head);

    memcpy(dst, dev->buffer + dev->head, first);

    if (len > first)
        memcpy(dst + first, dev->buffer, len - first);
}

static bool sbpipe_read_ready(struct sbpipe_device *dev)
{
    unsigned long flags;
    bool ready;

    spin_lock_irqsave(&dev->lock, flags);
    ready = (dev->count > 0 || dev->writers == 0);
    spin_unlock_irqrestore(&dev->lock, flags);

    return ready;
}

static bool sbpipe_has_space(struct sbpipe_device *dev,
                             size_t needed)
{
    unsigned long flags;
    bool ready;

    spin_lock_irqsave(&dev->lock, flags);
    ready = (dev->capacity - dev->count >= needed);
    spin_unlock_irqrestore(&dev->lock, flags);

    return ready;
}

/* =========================================================
 * OPEN
 * ========================================================= */

static int sbpipe_open(struct inode *inode, struct file *filp)
{
    struct sbpipe_device *dev;
    unsigned long flags;
    int ret;

    dev = container_of(inode->i_cdev,
                       struct sbpipe_device, cdev);

    ret = stream_open(inode, filp);
    if (ret)
        return ret;

    filp->private_data = dev;

    spin_lock_irqsave(&dev->lock, flags);

    if (filp->f_mode & FMODE_READ)
        dev->readers++;

    if (filp->f_mode & FMODE_WRITE)
        dev->writers++;

    spin_unlock_irqrestore(&dev->lock, flags);

    wake_up_interruptible(&dev->read_queue);
    wake_up_interruptible(&dev->write_queue);

    pr_info("sbpipe: opened minor=%d\n", MINOR(dev->devt));

    return 0;
}

/* =========================================================
 * RELEASE
 * ========================================================= */

static int sbpipe_release(struct inode *inode, struct file *filp)
{
    struct sbpipe_device *dev = filp->private_data;
    unsigned long flags;

    spin_lock_irqsave(&dev->lock, flags);

    if ((filp->f_mode & FMODE_READ) && dev->readers > 0)
        dev->readers--;

    if ((filp->f_mode & FMODE_WRITE) && dev->writers > 0)
        dev->writers--;

    spin_unlock_irqrestore(&dev->lock, flags);

    wake_up_interruptible(&dev->read_queue);
    wake_up_interruptible(&dev->write_queue);

    pr_info("sbpipe: released minor=%d\n", MINOR(dev->devt));

    return 0;
}

/* =========================================================
 * READ - FIFO, BLOCKING / NON-BLOCKING
 * ========================================================= */

static ssize_t sbpipe_read(struct file *filp,
                           char __user *user_buf,
                           size_t count,
                           loff_t *ppos)
{
    struct sbpipe_device *dev = filp->private_data;
    char *tmp;
    size_t max_read;
    size_t n;
    unsigned long flags;
    int ret;

    if (count == 0)
        return 0;

    max_read = min(count, dev->capacity);

    tmp = kvmalloc(max_read, GFP_KERNEL);
    if (!tmp)
        return -ENOMEM;

    ret = mutex_lock_interruptible(&dev->read_mutex);
    if (ret) {
        ret = -ERESTARTSYS;
        goto out_free;
    }

    for (;;) {
        spin_lock_irqsave(&dev->lock, flags);

        if (dev->count > 0) {
            n = min(max_read, dev->count);

            ring_copy_out(dev, tmp, n);

            spin_unlock_irqrestore(&dev->lock, flags);
            break;
        }

        if (dev->writers == 0) {
            spin_unlock_irqrestore(&dev->lock, flags);
            ret = 0; /* EOF */
            goto out_unlock;
        }

        spin_unlock_irqrestore(&dev->lock, flags);

        if (filp->f_flags & O_NONBLOCK) {
            ret = -EAGAIN;
            goto out_unlock;
        }

        ret = wait_event_interruptible(
            dev->read_queue,
            sbpipe_read_ready(dev));

        if (ret) {
            ret = -ERESTARTSYS;
            goto out_unlock;
        }
    }

    /*
     * Khong giu spinlock khi copy_to_user.
     * read_mutex dam bao reader khac khong lay mat du lieu.
     * Writer chi co the them du lieu vao tail.
     */
    if (copy_to_user(user_buf, tmp, n)) {
        ret = -EFAULT;
        goto out_unlock;
    }

    /* Chi xoa du lieu sau khi copy_to_user thanh cong */
    /*
     * BUGGY VERSION:
     * Co tinh bo spinlock khi cap nhat head va count.
     * Reader va writer co the tranh chap du lieu.
     */

    dev->head = (dev->head + n) % dev->capacity;
    dev->count -= n;

    wake_up_interruptible(&dev->write_queue);

    ret = n;

out_unlock:
    mutex_unlock(&dev->read_mutex);

out_free:
    kvfree(tmp);

    return ret;
}

/* =========================================================
 * WRITE - FIFO, BLOCKING / NON-BLOCKING
 * Atomic write toi da 64 byte.
 * ========================================================= */

static ssize_t sbpipe_write(struct file *filp,
                            const char __user *user_buf,
                            size_t count,
                            loff_t *ppos)
{
    struct sbpipe_device *dev = filp->private_data;
    char *tmp;
    size_t done = 0;
    size_t n;
    size_t free_space;
    unsigned long flags;
    int ret;

    if (count == 0)
        return 0;

    if (count > MAX_RW_COUNT)
        count = MAX_RW_COUNT;

    /*
     * Sao chep toan bo du lieu vao kernel truoc khi thay doi
     * ring buffer. Neu con tro userspace loi, buffer khong doi.
     */
    tmp = kvmalloc(count, GFP_KERNEL);
    if (!tmp)
        return -ENOMEM;

    if (copy_from_user(tmp, user_buf, count)) {
        ret = -EFAULT;
        goto out_free;
    }

    ret = mutex_lock_interruptible(&dev->write_mutex);
    if (ret) {
        ret = -ERESTARTSYS;
        goto out_free;
    }

    /*
     * Atomic write: count <= 64.
     * Cho den khi du cho cho toan bo write.
     */
    if (count <= ATOMIC_WRITE_MAX) {

        if (filp->f_flags & O_NONBLOCK) {
            if (!sbpipe_has_space(dev, count)) {
                ret = -EAGAIN;
                goto out_unlock;
            }
        } else {
            ret = wait_event_interruptible(
                dev->write_queue,
                sbpipe_has_space(dev, count));

            if (ret) {
                ret = -ERESTARTSYS;
                goto out_unlock;
            }
        }

        spin_lock_irqsave(&dev->lock, flags);

        ring_copy_in(dev, tmp, count);

        spin_unlock_irqrestore(&dev->lock, flags);

        wake_up_interruptible(&dev->read_queue);

        ret = count;
        goto out_unlock;
    }

    /*
     * Write lon hon 64 byte:
     * Co the ghi tung phan, nhung write_mutex duoc giu
     * trong toan bo syscall de tranh interleaving.
     */
    while (done < count) {

        spin_lock_irqsave(&dev->lock, flags);

        free_space = dev->capacity - dev->count;

        if (free_space > 0) {
            n = min(free_space, count - done);

            ring_copy_in(dev, tmp + done, n);

            spin_unlock_irqrestore(&dev->lock, flags);

            done += n;

            wake_up_interruptible(&dev->read_queue);

            continue;
        }

        spin_unlock_irqrestore(&dev->lock, flags);

        if (filp->f_flags & O_NONBLOCK) {
            ret = done ? (ssize_t)done : -EAGAIN;
            goto out_unlock;
        }

        ret = wait_event_interruptible(
            dev->write_queue,
            sbpipe_has_space(dev, 1));

        if (ret) {
            ret = done ? (ssize_t)done : -ERESTARTSYS;
            goto out_unlock;
        }
    }

    ret = done;

out_unlock:
    mutex_unlock(&dev->write_mutex);

out_free:
    kvfree(tmp);

    return ret;
}

/* =========================================================
 * POLL
 * ========================================================= */

static __poll_t sbpipe_poll(struct file *filp,
                            poll_table *wait)
{
    struct sbpipe_device *dev = filp->private_data;
    unsigned long flags;
    __poll_t mask = 0;

    poll_wait(filp, &dev->read_queue, wait);
    poll_wait(filp, &dev->write_queue, wait);

    spin_lock_irqsave(&dev->lock, flags);

    if (dev->count > 0)
        mask |= EPOLLIN | EPOLLRDNORM;

    if (dev->count < dev->capacity)
        mask |= EPOLLOUT | EPOLLWRNORM;

    spin_unlock_irqrestore(&dev->lock, flags);

    return mask;
}

/* =========================================================
 * FILE OPERATIONS
 * ========================================================= */

static const struct file_operations sbpipe_fops = {
    .owner   = THIS_MODULE,
    .open    = sbpipe_open,
    .release = sbpipe_release,
    .read    = sbpipe_read,
    .write   = sbpipe_write,
    .poll    = sbpipe_poll,
    .llseek  = noop_llseek,
};

/* =========================================================
 * MODULE INIT
 * ========================================================= */

static int __init sbpipe_init(void)
{
    int ret;
    int i;
    int created = 0;

    const char *node_names[DEVICE_COUNT] = {
        NODE_NAME0,
        NODE_NAME1
    };

    if (capacity < ATOMIC_WRITE_MAX) {
        pr_err("sbpipe: capacity must be at least %d\n",
               ATOMIC_WRITE_MAX);
        return -EINVAL;
    }

    /* Khoi tao hai ring buffer doc lap */
    for (i = 0; i < DEVICE_COUNT; i++) {

        devices[i].capacity = capacity;

        devices[i].buffer = kvzalloc(capacity, GFP_KERNEL);

        if (!devices[i].buffer) {
            ret = -ENOMEM;
            goto err_buffers;
        }

        spin_lock_init(&devices[i].lock);

        mutex_init(&devices[i].read_mutex);
        mutex_init(&devices[i].write_mutex);

        init_waitqueue_head(&devices[i].read_queue);
        init_waitqueue_head(&devices[i].write_queue);

        devices[i].head = 0;
        devices[i].tail = 0;
        devices[i].count = 0;
        devices[i].readers = 0;
        devices[i].writers = 0;
    }

    /* Cap phat major/minor dong */
    ret = alloc_chrdev_region(&devices[0].devt,
                              0,
                              DEVICE_COUNT,
                              DEVICE_NAME);

    if (ret < 0)
        goto err_buffers;

    for (i = 0; i < DEVICE_COUNT; i++)
        devices[i].devt = devices[0].devt + i;

    /* Tao device class - API Linux 6.4+ */
    sbpipe_class = class_create(DEVICE_NAME);

    if (IS_ERR(sbpipe_class)) {
        ret = PTR_ERR(sbpipe_class);
        goto err_chrdev;
    }

    /* Dang ky hai character device */
    for (i = 0; i < DEVICE_COUNT; i++) {

        cdev_init(&devices[i].cdev, &sbpipe_fops);
        devices[i].cdev.owner = THIS_MODULE;

        ret = cdev_add(&devices[i].cdev,
                       devices[i].devt,
                       1);

        if (ret < 0)
            goto err_nodes;

        if (IS_ERR(device_create(sbpipe_class,
                                 NULL,
                                 devices[i].devt,
                                 NULL,
                                 "%s",
                                 node_names[i]))) {

            ret = -ENOMEM;
            cdev_del(&devices[i].cdev);
            goto err_nodes;
        }

        created++;

        pr_info("sbpipe: registered %s major=%d minor=%d\n",
                node_names[i],
                MAJOR(devices[i].devt),
                MINOR(devices[i].devt));
    }

    pr_info("sbpipe: initialized %d devices, capacity=%u bytes\n",
            DEVICE_COUNT, capacity);

    return 0;

err_nodes:
    while (created > 0) {
        created--;

        device_destroy(sbpipe_class, devices[created].devt);
        cdev_del(&devices[created].cdev);
    }

    class_destroy(sbpipe_class);

err_chrdev:
    unregister_chrdev_region(devices[0].devt, DEVICE_COUNT);

err_buffers:
    for (i = 0; i < DEVICE_COUNT; i++)
        kvfree(devices[i].buffer);

    return ret;
}

/* =========================================================
 * MODULE EXIT
 * ========================================================= */

static void __exit sbpipe_exit(void)
{
    int i;

    for (i = 0; i < DEVICE_COUNT; i++) {
        device_destroy(sbpipe_class, devices[i].devt);
        cdev_del(&devices[i].cdev);
        kvfree(devices[i].buffer);
    }

    class_destroy(sbpipe_class);

    unregister_chrdev_region(devices[0].devt, DEVICE_COUNT);

    pr_info("sbpipe: module unloaded\n");
}

module_init(sbpipe_init);
module_exit(sbpipe_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Two independent FIFO stream devices with blocking I/O");
