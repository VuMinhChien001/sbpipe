# SBPIPE - Đồ án Mini Project Lập trình Driver Linux

## 1. Giới thiệu dự án

SBPIPE là Linux Kernel Character Device Driver triển khai hai thiết bị truyền dữ liệu theo cơ chế FIFO (First In, First Out):

- `/dev/sbpipe0`
- `/dev/sbpipe1`

Mỗi thiết bị sử dụng một ring buffer độc lập để lưu trữ dữ liệu tạm thời giữa các tiến trình đọc và ghi. Hai thiết bị có trạng thái bộ đệm riêng biệt, không chia sẻ dữ liệu với nhau.

Dự án tập trung triển khai các chức năng:

- Đọc và ghi dữ liệu theo thứ tự FIFO.
- Hỗ trợ chế độ blocking và non-blocking.
- Đồng bộ truy cập ring buffer khi có nhiều tiến trình hoạt động đồng thời.
- Hỗ trợ cơ chế `poll()` để kiểm tra trạng thái đọc và ghi.
- Xử lý các trường hợp EOF, EFAULT và tín hiệu ngắt.
- Bảo đảm tính nguyên tử đối với thao tác ghi có kích thước không vượt quá 64 byte.
- Hỗ trợ đặc tính stream, không cho phép thay đổi vị trí đọc/ghi bằng `lseek()`.
- Quản lý vòng đời module và thiết bị ký tự.

## 2. Môi trường thực hiện

### 2.1. Máy chủ và môi trường phát triển

- Hệ điều hành máy chủ: Windows 11.
- Môi trường Linux: WSL2 Ubuntu 26.04 LTS.
- Trình biên dịch: GCC 13.
- Công cụ biên dịch: GNU Make.
- Mã nguồn Linux kernel dùng để biên dịch module: Linux 7.0.14.

### 2.2. Máy ảo kiểm thử

- Nền tảng ảo hóa: QEMU.
- Hệ điều hành: Ubuntu 26.04 LTS.
- Kiến trúc: x86-64.
- Phiên bản kernel đang chạy: Linux 7.0.14.
- Số CPU ảo: 2.
- RAM: 2048 MB.

Module được biên dịch trong WSL2 bằng mã nguồn kernel tương ứng, sau đó được chuyển sang máy ảo QEMU để nạp và kiểm thử.

## 3. Cấu trúc thư mục dự án

```text
sbpipe/
├── sbpipe.c
├── Makefile
├── README.md
├── .gitignore
├── backup/
│   ├── Makefile_pass
│   └── sbpipe_pass.c
├── buggy/
│   ├── Makefile
│   └── sbpipe.c
├── scripts/
│   ├── check_module.sh
│   ├── run_stress.sh
│   └── run_all_tests.sh
└── tests/
    └── stress_sbpipe.py
```

### Ý nghĩa các thành phần

- `sbpipe.c`: mã nguồn phiên bản driver chính thức, có đầy đủ cơ chế đồng bộ.
- `Makefile`: cấu hình biên dịch kernel module.
- `README.md`: tài liệu giới thiệu, hướng dẫn biên dịch và kiểm thử dự án.
- `.gitignore`: loại trừ các tệp sinh ra trong quá trình biên dịch và kiểm thử khỏi Git.
- `backup/`: lưu bản mã nguồn hoạt động đúng để phục hồi và đối chiếu.
- `buggy/`: chứa phiên bản cố ý loại bỏ một thao tác đồng bộ để thử nghiệm lỗi race condition.
- `scripts/check_module.sh`: kiểm tra trạng thái module, sự tồn tại của thiết bị, tham số dung lượng và lỗi kernel nghiêm trọng.
- `scripts/run_stress.sh`: sao chép chương trình kiểm thử sang QEMU và chạy bài kiểm thử tải.
- `scripts/run_all_tests.sh`: thực hiện kiểm tra module và chạy bài kiểm thử tải.
- `tests/stress_sbpipe.py`: chương trình kiểm thử đồng thời nhiều tiến trình đọc và ghi, có cơ chế tự xác minh dữ liệu.

## 4. Biên dịch kernel module

Thực hiện trong WSL tại thư mục dự án:

```bash
cd ~/kernel-work/sbpipe
make
```

Lệnh `make` sử dụng Makefile để gọi hệ thống build của mã nguồn Linux kernel.

Trong môi trường phát triển hiện tại, đường dẫn kernel được cấu hình trong Makefile là:

```text
/home/chien01/kernel-work/linux-7.0.14
```

Đây là đường dẫn cụ thể của môi trường WSL đang sử dụng. Nếu chuyển dự án sang máy khác, cần điều chỉnh biến `KDIR` trong Makefile cho phù hợp.

Sau khi biên dịch thành công, module `sbpipe.ko` được tạo trong thư mục dự án.

Để xóa các tệp sinh ra trong quá trình biên dịch:

```bash
make clean
```

## 5. Cài đặt và nạp module trên QEMU

### 5.1. Chép module sang máy ảo

Đảm bảo QEMU đang chạy. Thực hiện trong WSL:

```bash
cd ~/kernel-work/sbpipe
scp -P 2222 sbpipe.ko student@localhost:~/modules/
```

Lệnh trên sử dụng SSH để chuyển tệp kernel module từ WSL sang thư mục `~/modules/` trong máy ảo QEMU.

### 5.2. Kết nối tới máy ảo

Từ WSL, thực hiện:

```bash
ssh -p 2222 student@localhost
```

### 5.3. Nạp module

Trong máy ảo QEMU:

```bash
sudo insmod ~/modules/sbpipe.ko capacity=128
```

Tham số `capacity` quy định dung lượng ring buffer của mỗi thiết bị. Giá trị mặc định được khai báo trong module là 4096 byte nếu không truyền tham số.

Trong các bài kiểm thử của dự án, dung lượng 128 byte được sử dụng để thuận tiện kiểm tra trạng thái đầy và rỗng của bộ đệm.

Kiểm tra module đã được nạp:

```bash
lsmod | grep sbpipe
```

Kiểm tra hai thiết bị:

```bash
ls -l /dev/sbpipe*
```

Kiểm tra tham số dung lượng:

```bash
cat /sys/module/sbpipe/parameters/capacity
```

Kết quả mong đợi của tham số dung lượng khi nạp với `capacity=128` là:

```text
128
```

## 6. Các chức năng đã kiểm thử

Các chức năng dưới đây đã được kiểm tra riêng trên máy ảo QEMU:

1. Nạp module và tạo hai thiết bị `/dev/sbpipe0`, `/dev/sbpipe1`.
2. Đọc và ghi dữ liệu theo thứ tự FIFO.
3. Kiểm tra tính độc lập của hai thiết bị bằng cách ghi dữ liệu khác nhau vào từng thiết bị.
4. Kiểm tra EOF khi bộ đệm rỗng và không còn tiến trình ghi.
5. Kiểm tra chế độ non-blocking khi đọc và ghi, bao gồm trường hợp trả về `EAGAIN`.
6. Kiểm tra tiến trình đọc và ghi được đánh thức khi điều kiện hoạt động thay đổi.
7. Kiểm tra trạng thái đọc và ghi thông qua `poll()`.
8. Kiểm tra lỗi `EFAULT` khi truyền con trỏ bộ nhớ không hợp lệ và xác minh dữ liệu trong bộ đệm không bị thay đổi ngoài ý muốn.
9. Kiểm tra việc xử lý tín hiệu khi tiến trình đang chờ đọc hoặc ghi; chương trình phía người dùng nhận lỗi `EINTR`.
10. Kiểm tra tính nguyên tử của các thao tác ghi có kích thước không vượt quá 64 byte.
11. Kiểm tra đặc tính stream và lỗi `ESPIPE` khi gọi `lseek()`.
12. Kiểm tra việc không thể gỡ module khi vẫn còn tiến trình mở thiết bị.

Các bài kiểm thử chức năng được thực hiện riêng bằng các chương trình và lệnh kiểm tra trên máy ảo QEMU.

## 7. Kiểm thử đồng thời (Stress Test)

Chương trình `tests/stress_sbpipe.py` được thiết kế để kiểm tra khả năng hoạt động đồng thời của driver khi có nhiều tiến trình cùng đọc và ghi dữ liệu.

### 7.1. Cấu hình kiểm thử

- 4 tiến trình ghi dữ liệu.
- 4 tiến trình đọc dữ liệu.
- Thời gian chạy tối thiểu 65 giây.
- Mỗi bản ghi có kích thước 32 byte.
- Mỗi bản ghi chứa thông tin định danh tiến trình ghi, số thứ tự và dữ liệu kiểm tra.

### 7.2. Cơ chế xác minh dữ liệu

Chương trình kiểm thử tự xác minh dữ liệu nhận được thông qua:

- Kiểm tra kích thước và cấu trúc bản ghi.
- Kiểm tra mã kiểm tra dữ liệu (checksum).
- Phát hiện bản ghi bị trùng lặp.
- Phát hiện bản ghi bị thiếu hoặc thừa.
- Đối chiếu số lượng bản ghi đã ghi và đã nhận của từng tiến trình.

Bài kiểm thử chỉ được xem là thành công khi dữ liệu nhận được đáp ứng các điều kiện xác minh của chương trình.

### 7.3. Cách chạy kiểm thử

Chạy toàn bộ bộ kiểm thử tự động từ WSL:

```bash
cd ~/kernel-work/sbpipe
./scripts/run_all_tests.sh
```

Chạy riêng bài kiểm thử tải:

```bash
./scripts/run_stress.sh
```

Điều kiện để chạy các script:

- QEMU đang hoạt động.
- SSH tới `student@localhost` qua cổng 2222 sử dụng được.
- Module `sbpipe` đã được nạp trong máy ảo.
- Người dùng có quyền thực hiện các thao tác kiểm tra cần thiết.

Script `run_all_tests.sh` thực hiện các công việc:

1. Sao chép chương trình kiểm thử và script kiểm tra module sang QEMU.
2. Kiểm tra module đã được nạp.
3. Kiểm tra sự tồn tại của hai thiết bị.
4. Kiểm tra tham số dung lượng.
5. Kiểm tra các lỗi kernel nghiêm trọng thông qua `dmesg`.
6. Chạy bài kiểm thử tải với 4 tiến trình ghi và 4 tiến trình đọc.

Lưu ý: Script tự động không chạy lại toàn bộ các kiểm thử chức năng được liệt kê ở mục 6. Những kiểm thử đó đã được thực hiện riêng trong quá trình phát triển và kiểm chứng driver.

### 7.4. Kết quả kiểm thử phiên bản đúng

Trong lần chạy tự động gần nhất, phiên bản driver chính thức đạt kết quả:

- Thời gian kiểm thử: 65,08 giây.
- Số tiến trình ghi: 4.
- Số tiến trình đọc: 4.
- Tổng dữ liệu nhận được: 1.846.048 byte.
- Writer 0: 14.394 bản ghi.
- Writer 1: 14.402 bản ghi.
- Writer 2: 14.392 bản ghi.
- Writer 3: 14.501 bản ghi.

Chương trình không phát hiện bản ghi bị thiếu, trùng lặp hoặc sai checksum.

Kết quả:

```text
STRESS TEST: PASS
ALL TESTS: PASS
```

## 8. Thử nghiệm phiên bản lỗi đồng bộ

Để đánh giá vai trò của cơ chế đồng bộ, dự án có thêm phiên bản lỗi trong thư mục `buggy/`.

Phiên bản này cố ý loại bỏ thao tác khóa spinlock khi cập nhật hai trường trạng thái `head` và `count` của ring buffer trong quá trình đọc.

Đây là thay đổi nhằm mô phỏng lỗi race condition khi nhiều tiến trình cùng truy cập và cập nhật dữ liệu dùng chung mà không được bảo vệ đầy đủ bằng cơ chế đồng bộ.

### 8.1. Quá trình thử nghiệm

1. Lưu phiên bản hoạt động đúng trong thư mục `backup/`.
2. Tạo và biên dịch phiên bản lỗi trong thư mục `buggy/`.
3. Nạp phiên bản lỗi vào máy ảo QEMU.
4. Chạy bài kiểm thử tải với 4 tiến trình ghi và 4 tiến trình đọc.
5. Đối chiếu dữ liệu thực tế nhận được với dữ liệu dự kiến.
6. Ghi nhận kết quả kiểm thử thất bại do xuất hiện bản ghi thiếu hoặc thừa.
7. Gỡ phiên bản lỗi, khôi phục mã nguồn đúng, biên dịch và kiểm thử lại.

### 8.2. Kết quả phiên bản lỗi

Trong lần chạy kiểm thử phiên bản lỗi:

| Tiến trình ghi | Số bản ghi dự kiến | Số bản ghi nhận được |
|---|---:|---:|
| Writer 0 | 10.853 | 10.834 |
| Writer 1 | 10.931 | 10.903 |
| Writer 2 | 10.867 | 10.903 |
| Writer 3 | 10.931 | 10.943 |

Chương trình phát hiện dữ liệu thiếu hoặc thừa và kết luận:

```text
STRESS TEST: FAIL
```

Kết quả cho thấy phiên bản lỗi không bảo đảm được tính toàn vẹn dữ liệu khi có nhiều tiến trình truy cập đồng thời.

### 8.3. Kết quả sau khi khôi phục phiên bản đúng

Sau khi khôi phục mã nguồn từ thư mục `backup/`, biên dịch và nạp lại driver chính thức, bài kiểm thử tải được thực hiện lại.

Kết quả:

- Các tiến trình ghi và đọc hoạt động đồng thời.
- Không phát hiện bản ghi bị thiếu hoặc trùng lặp.
- Không phát hiện lỗi checksum.
- Bộ kiểm thử tự động hoàn thành thành công với kết quả `ALL TESTS: PASS`.

Thử nghiệm đối chiếu cho thấy việc bảo vệ trạng thái dùng chung của ring buffer bằng spinlock là cần thiết để tránh race condition và duy trì tính toàn vẹn dữ liệu.

## 9. Gỡ kernel module

Trước khi gỡ module, cần bảo đảm không còn tiến trình nào đang mở hai thiết bị.

Trong máy ảo QEMU, thực hiện:

```bash
sudo rmmod sbpipe
```

Kiểm tra module đã được gỡ:

```bash
lsmod | grep sbpipe
```

Nếu không có kết quả, module không còn xuất hiện trong danh sách module đang được nạp.

Kiểm tra hai thiết bị đã được xóa:

```bash
test ! -e /dev/sbpipe0 && test ! -e /dev/sbpipe1 && echo "Hai thiet bi da duoc go"
```

Khi module được gỡ thành công, hai node `/dev/sbpipe0` và `/dev/sbpipe1` cũng được xóa.

Nếu module vẫn đang được một tiến trình sử dụng, thao tác `rmmod` sẽ thất bại. Cần đóng các file descriptor liên quan rồi thực hiện lại.

## 10. Kết luận

Dự án SBPIPE đã xây dựng và kiểm thử Linux Kernel Character Device Driver với hai thiết bị truyền dữ liệu độc lập sử dụng ring buffer.

Các chức năng đọc, ghi, FIFO, blocking/non-blocking, poll, xử lý lỗi và quản lý vòng đời module đã được triển khai và kiểm chứng trên máy ảo QEMU sử dụng Linux kernel 7.0.14.

Bài kiểm thử đồng thời với 4 tiến trình ghi và 4 tiến trình đọc trong ít nhất 65 giây cho thấy phiên bản chính thức có thể duy trì tính toàn vẹn dữ liệu trong điều kiện kiểm thử.

Thử nghiệm phiên bản lỗi đồng bộ cũng cho thấy việc thiếu bảo vệ khi cập nhật trạng thái ring buffer có thể dẫn đến race condition và làm sai lệch dữ liệu.

Qua quá trình thực hiện, dự án giúp củng cố kiến thức về Linux Character Device Driver, ring buffer, spinlock, wait queue, đồng bộ hóa tiến trình và kiểm thử hệ thống.
