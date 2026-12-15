import math
import matplotlib.pyplot as plt

# The exact 29 taps running inside your STM32 firmware
h = [
  -0.0051, -0.0084, -0.0112, -0.0098,  0.0000,  0.0202,  0.0489,
   0.0798,  0.1042,  0.1146,  0.1042,  0.0798,  0.0489,  0.0202,
   0.0000, -0.0098, -0.0112, -0.0084, -0.0051,  0.0000,  0.0051,
   0.0084,  0.1146,  0.0098,  0.0000, -0.0098, -0.0112, -0.0084, -0.0051
]

N = len(h)
fs = 50.0  # 50 Hz sampling rate
num_points = 500

freqs = [i * (fs / 2.0) / num_points for i in range(num_points)]
mag_db = []
phase_rad = []

for f in freqs:
    omega = 2.0 * math.pi * f / fs
    real_part = sum(h[n] * math.cos(n * omega) for n in range(N))
    imag_part = sum(-h[n] * math.sin(n * omega) for n in range(N))
    
    mag = math.sqrt(real_part**2 + imag_part**2)
    db = 20.0 * math.log10(max(mag, 1e-4))
    mag_db.append(db)
    
    phase = math.atan2(imag_part, real_part)
    phase_rad.append(phase)

# Unwrap phase manually for continuous display
unwrapped_phase = [phase_rad[0]]
for i in range(1, len(phase_rad)):
    diff = phase_rad[i] - phase_rad[i - 1]
    if diff > math.pi:
        diff -= 2 * math.pi
    elif diff < -math.pi:
        diff += 2 * math.pi
    unwrapped_phase.append(unwrapped_phase[-1] + diff)

# Plotting
plt.rcParams.update({
    'font.family': 'serif',
    'font.size': 10,
    'axes.labelsize': 10,
    'axes.titlesize': 11,
    'figure.autolayout': True
})

fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(8, 6), sharex=True)

# 1. Magnitude Response
ax1.plot(freqs, mag_db, color='#d62728', lw=1.8, label='Filter Magnitude')
ax1.axvspan(0.5, 3.5, color='green', alpha=0.15, label='Passband (0.5–3.5 Hz / 30–210 BPM)')
ax1.set_ylabel('Magnitude (dB)')
ax1.set_title('Figure 4: Frequency and Phase Response of 29-Tap FIR Filter ($f_s = 50\\text{ Hz}$)')
ax1.set_ylim(-40, 5)
ax1.set_xlim(0, 15)
ax1.grid(True, linestyle='--', alpha=0.6)
ax1.legend(loc='lower right')

# 2. Linear Phase Response
ax2.plot(freqs, unwrapped_phase, color='#1f77b4', lw=1.8, label='Unwrapped Phase')
ax2.set_xlabel('Frequency (Hz)')
ax2.set_ylabel('Phase (radians)')
ax2.grid(True, linestyle='--', alpha=0.6)
ax2.legend(loc='lower left')

plt.tight_layout()
plt.savefig("figure4_fir_bode_plot.png", dpi=300)
print("SUCCESS: Graph saved as 'figure4_fir_bode_plot.png'!")
plt.show()
