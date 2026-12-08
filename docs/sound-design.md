# Âm thanh arcade

Game dùng một bộ phát đơn âm trên buzzer TIM13. Các motif ngắn dùng thang âm
Rê trưởng, có khoảng nghỉ giữa nốt và phần tăng/giảm âm đầu/cuối để tiếng mềm
hơn. Không phát nhạc nền lặp liên tục.

| Sự kiện | Âm thanh |
| --- | --- |
| Chọn chế độ / BTN 3 tạo ván mới | Giai điệu mở đầu 6 nốt, khoảng 0,39 giây |
| Phóng bóng | Hai nốt đi lên |
| Chạm paddle | Tiếng bật ngắn, nhẹ |
| Gạch cứng còn sống | Hai nốt trầm, khác tiếng phá gạch |
| Phá gạch thường | Hai nốt cao, sáng |
| Phá gạch có biểu tượng thưởng | Ba nốt nhận thưởng đi lên |
| Lên level | Giai điệu chúc mừng ngắn |
| Mất mạng | Ba nốt đi xuống |
| Hết mạng | Bốn nốt kết thúc đi xuống |
| BTN 2 kết thúc ván | Đoạn kết ngắn riêng |
| Pause | Hai nốt đi xuống, nhẹ |
| Resume | Hai nốt đi lên, nhẹ |

Một frame nhiều va chạm chỉ gửi một hiệu ứng: thưởng > phá gạch > chạm gạch
cứng > paddle. Bộ phát ưu tiên các sự kiện quan trọng như hết mạng/lên level
và không để tiếng va chạm liên tiếp cắt vụn giai điệu. Bắt đầu ván mới hoặc
pause/resume thay thế âm cũ ngay ở nhịp phát kế tiếp.

`buzzer_play()` chỉ gửi yêu cầu. TIM4 gọi `buzzer_tick_ms()` một lần mỗi 1 ms
để chuyển nốt và cập nhật PWM. Không còn `HAL_Delay()` trong bộ phát hay hai
bộ intro/fade chạy cạnh tranh. Tần số dựa trên clock APB1 và prescaler thực tế;
mức PWM được tính theo chu kỳ mỗi nốt, giới hạn tối đa 30% duty và kết thúc
bằng mức 0. Các lời gọi giữa main và interrupt được bảo vệ, giữ nguyên trạng
thái ngắt của bên gọi.

## Kiểm thử và nghe thử

```sh
python tools/render_preview.py
python tools/render_sound_preview.py
python tools/build_firmware.py
```

Kiểm thử chạy chính `buzzer.c` trên thanh ghi timer giả lập, kiểm tra cả 12
motif, kết thúc về im lặng, giới hạn PWM, clock/prescaler, ưu tiên, chống phát
lại liên tục và trạng thái ngắt. Kiểm thử game xác nhận các sự kiện thực tế
gọi đúng âm, gồm gạch nhiều mạng và va chạm nhiều bóng trong một frame.

Bản nghe thử: `build/audio-preview/NeonBreaker-sound-preview.wav`, dài 7,8 giây.
Thứ tự: mở đầu, phóng bóng, paddle, gạch cứng, phá gạch, thưởng, lên level,
mất mạng, hết mạng, kết thúc bằng BTN 2, pause, resume. Mỗi tiếng cũng có một
file WAV riêng trong cùng thư mục.

WAV mô phỏng các thành phần âm của PWM từ trace của bộ phát thật; buzzer và
vỏ mạch sẽ làm âm nghe thực tế khác đi. Cần nạp firmware để đánh giá trực tiếp
trên bo.
