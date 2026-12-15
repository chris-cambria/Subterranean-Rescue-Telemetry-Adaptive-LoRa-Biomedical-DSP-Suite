%% Real-Time STM32 vs. MATLAB Offline DSP Validation
clear; clc; close all;

%% 1. Load Real Hardware Telemetry Data
filename = 'dsp_final_data.csv';
opts = detectImportOptions(filename);
opts.VariableNamingRule = 'preserve';
data = readtable(filename, opts);

% Extract channels
t = data{:, 1};           % Time (s)
raw_hp = data{:, 2};      % Hardware High-Pass Input
fir_stm32 = data{:, 3};   % STM32 Real-Time Filter Output
accel_z = data{:, 4};     % MPU6050 Acceleration Z

% Trim initial contact settling transient (t >= 2.0s)
valid_idx = find(t >= 2.0);
t = t(valid_idx) - 2.0;
raw_hp = raw_hp(valid_idx);
fir_stm32 = fir_stm32(valid_idx);
accel_z = accel_z(valid_idx);

fs = 50.0; % Sampling frequency (Hz)
N = length(raw_hp);

%% 2. Define the Identical 29-Tap FIR Filter
b = [ ...
  -0.0051, -0.0084, -0.0112, -0.0098,  0.0000,  0.0202,  0.0489, ...
   0.0798,  0.1042,  0.1146,  0.1042,  0.0798,  0.0489,  0.0202, ...
   0.0000, -0.0098, -0.0112, -0.0084, -0.0051,  0.0000,  0.0051, ...
   0.0084,  0.1146,  0.0098,  0.0000, -0.0098, -0.0112, -0.0084, -0.0051 ...
];
a = 1.0;

%% 3. Execute MATLAB Offline Filtering (Direct Form FIR)
fir_matlab = filter(b, a, raw_hp);

%% 4. Error Analysis & Quantitative Verification
% Truncate filter warm-up (first 29 samples)
test_idx = 30:N;
diff_err = fir_stm32(test_idx) - fir_matlab(test_idx);

mae = mean(abs(diff_err));
rmse = sqrt(mean(diff_err.^2));
corr_coeff = corrcoef(fir_stm32(test_idx), fir_matlab(test_idx));
rho = corr_coeff(1, 2);

fprintf('--- MATLAB vs. STM32 FIR Verification Metrics ---\n');
fprintf('Mean Absolute Error (MAE):     %.4e\n', mae);
fprintf('Root Mean Square Error (RMSE): %.4e\n', rmse);
fprintf('Pearson Correlation (rho):     %.6f\n', rho);

%% 5. Plot Comparative Validation Figure
figure('Color', 'w', 'Position', [100, 100, 850, 700]);

% Subplot 1: Direct Waveform Overlay
subplot(3, 1, 1);
plot(t, fir_stm32, 'r-', 'LineWidth', 1.5, 'DisplayName', 'STM32 Real-Time Output');
hold on;
plot(t, fir_matlab, 'b--', 'LineWidth', 1.2, 'DisplayName', 'MATLAB Theoretical Model');
grid on;
ylabel('Amplitude (a.u.)');
title('Hardware-in-the-Loop Validation: STM32 Cortex-M4 vs. MATLAB 64-bit Simulation');
legend('Location', 'northeast');
xlim([0, max(t)]);

% Subplot 2: Difference / Residual Numerical Drift
subplot(3, 1, 2);
plot(t(test_idx), diff_err, 'k-', 'LineWidth', 1.0);
grid on;
ylabel('\Delta Error (a.u.)');
title(sprintf('Residual Difference: RMSE = %.2e | Pearson Correlation \\rho = %.6f', rmse, rho));
xlim([0, max(t)]);

% Subplot 3: Spectral Overlay (FFT)
subplot(3, 1, 3);
L = length(test_idx);
f_axis = (0:(L/2)) * (fs / L);

fft_stm32 = abs(fft(fir_stm32(test_idx) - mean(fir_stm32(test_idx)))) * (2 / L);
fft_matlab = abs(fft(fir_matlab(test_idx) - mean(fir_matlab(test_idx)))) * (2 / L);

plot(f_axis, fft_stm32(1:L/2+1), 'r-', 'LineWidth', 1.5, 'DisplayName', 'STM32 FFT');
hold on;
plot(f_axis, fft_matlab(1:L/2+1), 'b--', 'LineWidth', 1.2, 'DisplayName', 'MATLAB FFT');
grid on;
xlim([0, 8.0]);
xlabel('Frequency (Hz)');
ylabel('Magnitude');
title('Comparative Spectrum (Passband Validation)');
legend('Location', 'northeast');

saveas(gcf, 'matlab_stm32_comparison.png');
fprintf('SUCCESS: Plot saved as matlab_stm32_comparison.png\n');