import serial
import csv
import time
import math
import matplotlib.pyplot as plt

# ----------------- CONFIGURATION -----------------
PORT = "COM8"         # Set to your active ST-LINK COM port
BAUD = 115200
DURATION = 20          # 20 seconds capture
CSV_FILE = "dsp_final_data.csv"
PLOT_FILE = "final_dsp_publication_plot.png"
# -------------------------------------------------

print(f"Connecting to {PORT}...")
try:
    ser = serial.Serial(PORT, BAUD, timeout=2)
except Exception as e:
    print(f"Port Error: {e}")
    exit(1)

time.sleep(1.5)

times, raw_hp, fir_sig, accel_z, bpm_vals = [], [], [], [], []
start_time = time.time()

print("Capturing 20s run. Keep your finger steadily on the MAX30102...")

with open(CSV_FILE, mode="w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["Time_s", "Raw_HP", "FIR_Filtered", "Accel_Z_g", "BPM"])
    
    while (time.time() - start_time) < DURATION:
        line = ser.readline().decode('utf-8', errors='ignore').strip()
        if not line or line.startswith("Raw"):
            continue

        parts = line.split(',')
        if len(parts) == 4:
            try:
                val_hp = float(parts[0])
                val_fir = float(parts[1])
                val_acc = float(parts[2])
                val_bpm = float(parts[3])

                t = round(time.time() - start_time, 3)
                times.append(t)
                raw_hp.append(val_hp)
                fir_sig.append(val_fir)
                accel_z.append(val_acc)
                bpm_vals.append(val_bpm)

                writer.writerow([t, val_hp, val_fir, val_acc, val_bpm])
                f.flush()
                print(f"T: {t:5.2f}s | Raw_HP: {val_hp:7.1f} | FIR: {val_fir:7.1f} | Accel-Z: {val_acc:4.2f}g")
            except ValueError:
                continue

ser.close()

# ----------------- PLOTTING STAGE -----------------
if len(times) > 80:
    dt = (times[-1] - times[0]) / (len(times) - 1)
    fs = 1.0 / dt if dt > 0 else 50.0

    # Single-Sided DFT calculation
    N = len(fir_sig)
    mean_val = sum(fir_sig) / N
    detrended = [x - mean_val for x in fir_sig]

    freqs, fft_mag = [], []
    max_k = min(int((10.0 / fs) * N), N // 2)

    for k in range(1, max_k):
        freq = (k * fs) / N
        real = sum(detrended[n] * math.cos(2 * math.pi * k * n / N) for n in range(N))
        imag = sum(-detrended[n] * math.sin(2 * math.pi * k * n / N) for n in range(N))
        mag = (2.0 / N) * math.sqrt(real**2 + imag**2)
        freqs.append(freq)
        fft_mag.append(mag)

    plt.rcParams.update({
        'font.family': 'serif',
        'font.size': 10,
        'axes.labelsize': 10,
        'axes.titlesize': 11,
        'figure.autolayout': True
    })

    fig, (ax1, ax2, ax3) = plt.subplots(3, 1, figsize=(9, 8))

    # Panel 1: Time Domain Conditioning
    ax1.plot(times, raw_hp, color='#7f7f7f', alpha=0.55, lw=1.0, label='Raw DC-Removed PPG')
    ax1.plot(times, fir_sig, color='#d62728', lw=1.6, label='29-Tap FIR Bandpass (0.5–3.5 Hz)')
    ax1.set_ylabel('Amplitude (a.u.)')
    ax1.set_title('Real-Time PPG Signal Conditioning (STM32 Cortex-M4 DSP)')
    ax1.grid(True, linestyle='--', alpha=0.6)
    ax1.legend(loc='upper right')

    # Panel 2: Frequency Domain (FFT)
    ax2.plot(freqs, fft_mag, color='#1f77b4', lw=1.8, label='Filtered PPG Spectrum')
    ax2.axvspan(0.5, 3.5, color='green', alpha=0.15, label='Passband (30–210 BPM)')
    ax2.set_xlabel('Frequency (Hz)')
    ax2.set_ylabel('Magnitude')
    ax2.set_xlim(0, 8.0)
    ax2.grid(True, linestyle='--', alpha=0.6)
    ax2.legend(loc='upper right')

    # Panel 3: Kinematic Validation
    ax3.plot(times, accel_z, color='#2ca02c', lw=1.4, label='MPU6050 Accel-Z')
    ax3.set_xlabel('Time (seconds)')
    ax3.set_ylabel('Acceleration (g)')
    ax3.grid(True, linestyle='--', alpha=0.6)
    ax3.legend(loc='upper right')

    plt.tight_layout()
    plt.savefig(PLOT_FILE, dpi=300)
    print(f"\n[COMPLETE] 300 DPI publication plot saved as '{PLOT_FILE}'!")
    plt.show()
else:
    print("Insufficient samples collected. Check COM port assignment and finger contact.")
