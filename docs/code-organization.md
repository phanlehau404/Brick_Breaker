# Cấu trúc code game

Code game được chia theo trách nhiệm. Các module dùng chung mô hình dữ liệu,
nhưng mô hình dữ liệu không phụ thuộc driver LCD hoặc HAL.

| File | Trách nhiệm |
| --- | --- |
| `Core/Inc/breaker_config.h` | Kích thước, nút bấm, tốc độ, phần thưởng và nhịp cập nhật |
| `Core/Inc/breaker_model.h` | Kiểu dữ liệu `BreakerState`, `BreakerBall`, `BreakerPaddle`, `BreakerBrick` |
| `Core/Src/breaker_runtime.c` | Đọc điều khiển, chuyển trạng thái, điều phối mỗi lượt cập nhật |
| `Core/Src/breaker_session.c` | Khởi tạo ván, tạo gạch, xuất hiện từng hàng, level và phần thưởng |
| `Core/Src/breaker_motion.c` | Di chuyển, xử lý va chạm đồng thời, tốc độ và góc nảy |
| `Core/Src/breaker_contacts.c` | Hình học: quét đường đi, tìm tiếp xúc và phản xạ vector |
| `Core/Src/breaker_render.c` | Vẽ các màn hình, ghép tile trong RAM và cập nhật vùng thay đổi |
| `Core/Inc/breaker_palette.h` | Bảng màu RGB565 |

Mỗi module `.c` có header cùng tên chứa API của riêng module đó.

## Phân chia trách nhiệm

Runtime đọc điều khiển và điều phối cập nhật. Session quản lý ván chơi, gạch
và phần thưởng. Motion xử lý thứ tự va chạm; contacts cung cấp các phép tính
hình học. Renderer ghép cảnh từ trạng thái game và quản lý vùng cập nhật.
Driver button, sensor và buzzer phụ trách giao tiếp phần cứng.

## Thông số và giao diện

Thông số chơi: 50 cập nhật/giây, tốc độ tối thiểu 130 px/s
trước thưởng, góc tối thiểu 20°, UI hiển thị BTN 7/9 và các giới hạn phần thưởng.
Ánh xạ điều khiển vẫn dùng ID 8/10; chỉ nhãn hiển thị được đổi theo bàn phím.
BTN 1 dừng cập nhật game và chèn một khung pause nhỏ trên hình đang chơi.
Pause/resume chỉ ghép lại vùng 180 × 80 pixel của khung, giữ nguyên phần nền
xung quanh. Khi resume, vùng bị che được vẽ lại từ trạng thái game để khôi phục
bóng, gạch hoặc màn chờ bên dưới; nhịp kế tiếp mới tiếp tục chuyển động.
Nhấn BTN 1 hoặc nhấn mới BTN 7/9 để tiếp tục ván đang pause, giữ nguyên điểm,
mạng, level và phần thưởng. Nếu đang giữ nút hướng lúc pause, cần thả rồi nhấn
lại. Lượt nhấn nhanh được giữ đến lần cập nhật kế tiếp để paddle vẫn di chuyển;
nếu đang chờ phóng bóng thì lượt nhấn này cũng phóng bóng.
Thông báo quyền sử dụng đi kèm các thành phần HAL/CMSIS và tài nguyên font
nằm trong những file tương ứng. Entry point và callback STM32 tuân theo API
của bộ công cụ.

## Build và kiểm tra

```sh
python tools/render_preview.py
python tools/build_firmware.py
```

Script build nhận `--toolchain` trỏ đến thư mục `bin` của GNU Tools for STM32,
hoặc đọc `ARM_GCC_BIN`. Trên Windows, script cũng tìm toolchain trong cài đặt
STM32CubeIDE ở `C:/ST`. File ELF, BIN, MAP và log nằm trong `build/NeonBreaker`.
STM32CubeIDE tiếp tục lấy các file nguồn trong `Core/Src` qua cấu hình managed build.

Tên project là `NeonBreaker`; cấu hình CubeMX nằm trong `NeonBreaker.ioc`.
Script build đọc tên từ `.project`, tạo `NeonBreaker.elf`, `NeonBreaker.bin` và
`NeonBreaker.map` trong `build/NeonBreaker`. Cấu hình Debug của CubeIDE tạo
`Debug/NeonBreaker.elf`.

Các lệnh kiểm tra chạy logic, va chạm, input, audio và renderer trên máy tính.
Kết quả host cần được bổ sung bằng việc nạp firmware và kiểm tra trên bo thật.
