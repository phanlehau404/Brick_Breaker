# Đọc potentiometer

NeonBreaker lấy mẫu ADC1 qua DMA và chuyển dữ liệu vào bộ điều khiển paddle.
Đường dữ liệu gồm các bước:

1. `sensor_init()` bắt đầu chuyển đổi ADC1 channel 11, chân PC1, qua DMA.
2. DMA hoàn tất thì callback đánh dấu có mẫu mới.
3. Tác vụ timer 1 ms trong main gọi `sensor_read()`, nhận mẫu hoàn tất và bắt
   đầu lượt tiếp theo. ADC dùng single conversion, DMA dùng normal mode để
   mỗi lượt được hoàn tất trước khi khởi động lại.
4. `breaker_set_pot_sample()` chuyển dữ liệu vào trạng thái game và đánh dấu
   mẫu đầu tiên hợp lệ. Mẫu đầu tiên không tự động phóng bóng hoặc resume.
5. Logic paddle ánh xạ 819–3276 tương ứng toàn bộ hành trình trái–phải,
   giữ bộ lọc vị trí và khoảng chống rung hiện có.

Buffer DMA được căn theo word và đọc qua `volatile`. Giá trị 0 vẫn là mẫu hợp
lệ. Lỗi hoặc lượt đọc chưa hoàn tất sau 10 ms được dừng rồi thử lại, không chờ
vô hạn trong vòng điều khiển game. Không khởi động lại DMA khi lượt trước vẫn
đang chạy hoặc mẫu hoàn tất chưa được nhận.

Nhấn BTN 4 ở màn hình đầu để chọn potentiometer, rồi vặn núm để phóng bóng.
Nhãn màn hình vẫn là BTN 4; logic nhận BTN 5, tức ID 4 trong firmware.
BTN 1 và chế độ BTN 7/9 vẫn hoạt động như trước. Reset phần cứng quay lại chọn
chế độ; BTN 3 giữ chế độ hiện tại cho ván mới. Các luật gạch và tốc độ được giữ.

Kiểm thử host chạy chính `sensor.c` với HAL/DMA giả lập, gồm mẫu 0/4095,
819/3276, mẫu đến chậm, callback ADC khác, lỗi DMA, lỗi khởi động và timeout
kể cả khi bộ đếm thời gian tràn. Kiểm thử tích hợp đi qua buffer DMA → sensor →
runtime để xác nhận phóng bóng, hai biên paddle và resume. Đây là mô phỏng
đường nhận mẫu; vẫn cần nạp firmware để xác nhận trên bo thật.

```sh
python tools/render_preview.py
python tools/build_firmware.py
```

Firmware mới nằm trong `build/NeonBreaker/NeonBreaker.bin` của **thư mục hai
chế độ**.
