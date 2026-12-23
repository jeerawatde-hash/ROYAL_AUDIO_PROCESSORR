# ROYAL AUDIO PROCESSOR V1.3 — Effects Pack

## ฐานพัฒนา
รุ่นนี้ต่อยอดจากไฟล์ `ROYAL_AUDIO_PROCESSOR_V1_1_1_COMPLETE.zip` ที่ผู้ใช้ยืนยันว่าใช้งานได้
โดยคง JUCE AudioDeviceManager, Windows Audio device selector, 31-band EQ, Master Output,
Bypass และ Live Input Spectrum ไว้

**ไม่ได้ใช้ระบบ Auto Feedback / Auto Notch ของ V1.2** เพราะจากการทดสอบของผู้ใช้ทำให้เสียงวีดรุนแรงขึ้น
เริ่มต้นด้วย EQ Flat และเอฟเฟกต์เสริมที่ไม่สร้าง feedback path จากตัวตรวจจับอัตโนมัติ

## เอฟเฟกต์ที่เพิ่มใน V1.3

1. Noise Gate — ปรับ Threshold -90 ถึง -20 dB
2. Compressor — Threshold -60 ถึง 0 dB และ Ratio 1:1 ถึง 20:1
3. Reverb — Wet Mix 0–80%
4. Delay / Echo — Wet Mix 0–80%, เวลา 50–1000 ms และ internal feedback คงที่ระดับต่ำ
5. Stereo Width — 0–200% (100% คือค่าปกติ)
6. Exciter — เพิ่ม harmonic enhancement 0–100%
7. Peak Limiter — จำกัด Peak ตาม Ceiling -12 ถึง -0.1 dBFS (เริ่มต้น -1 dBFS)
8. 31-band Graphic EQ — คงช่วง +/-12 dB
9. Master Output — คงช่วง -24 ถึง +12 dB

ค่าเริ่มต้นตั้งให้เอฟเฟกต์ที่เพิ่มความดัง/เปลี่ยนโทนรุนแรงปิดอยู่:
- Gate: -90 dB (ปิด)
- Compressor: Ratio 1:1 (ปิด) จนกว่าผู้ใช้จะเพิ่ม Ratio
- Reverb Mix: 0%
- Delay Mix: 0%
- Stereo Width: 100%
- Exciter: 0%
- Limiter: ON ตลอดเวลา, Ceiling -1 dBFS

## สิ่งที่ยังไม่รวม
- Auto Feedback Suppression / Auto Notch: ปิดไว้โดยตั้งใจ เนื่องจากการทดสอบก่อนหน้าทำให้เกิดเสียงวีดรุนแรง
- Crossover 2/3/4-way และ multi-output routing: ต้องออกแบบ routing สำหรับแยกย่านความถี่ไปยัง output หลายชุดก่อน จึงจะใช้งานได้จริง ไม่ใส่ปุ่ม crossover หลอกในรุ่นนี้
- Virtual Audio Driver สำหรับประมวลผลเสียง Windows ทั้งระบบ: ยังไม่รวม
- ASIO backend และการทดสอบ Bluetooth/USB DAC เฉพาะรุ่น: ขึ้นกับ driver และต้องทดสอบบนเครื่องจริง

## Build บน Windows 10/11
ต้องติดตั้ง:
- Visual Studio 2022 (Desktop development with C++)
- CMake 3.22+
- Git
- Internet connection ครั้งแรกเพื่อให้ CMake FetchContent ดาวน์โหลด JUCE 8.0.6

วิธี build:
1. แตก ZIP
2. เปิด PowerShell ในโฟลเดอร์ที่มี `CMakeLists.txt`
3. รัน `powershell -ExecutionPolicy Bypass -File .\build_windows.ps1`
4. EXE จะอยู่ใน `build\ROYAL_AUDIO_PROCESSOR_artefacts\Release\`

## ข้อควรระวัง / สถานะการทดสอบ
- Source นี้ยังไม่ได้ compile หรือทดสอบกับอุปกรณ์จริงในสภาพแวดล้อมนี้
- เริ่มทดสอบด้วย Master Output ต่ำ, EQ Flat, Reverb/Delay/Exciter = 0
- อย่าเปิดลำโพงใกล้ไมโครโฟนหรือเปิด microphone monitoring หากเกิด feedback
- Limiter เป็น sample-peak limiter แบบ lightweight ไม่ใช่ True Peak / mastering limiter
- Compressor, Gate และ Limiter เป็น DSP พื้นฐาน ต้องฟังและปรับค่าให้เหมาะกับอุปกรณ์จริง
- ถ้าเสียงแตกหรือเกิดเสียงวีด ให้ลด Master Output และปิดการ monitor ไมค์ก่อน
