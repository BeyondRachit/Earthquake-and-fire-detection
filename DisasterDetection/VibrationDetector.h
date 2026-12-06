#pragma once

#include <math.h>
#include <stdint.h>

class VibrationDetector {
public:
  struct Acceleration {
    float x;
    float y;
    float z;
  };

  void update(const Acceleration& sample, uint32_t now) {
    const Acceleration difference = {
      sample.x - gravity.x, sample.y - gravity.y, sample.z - gravity.z
    };
    const float motion = sqrtf(squaredMagnitude(difference));

    if (!calibrated()) {
      calibrate(sample, difference, motion);
      return;
    }

    if (motion > peak) {
      peak = motion;
    }

    // Slowly follow the gravity vector so a new resting angle can settle.
    trackGravity(difference, 0.015f);

    if (!ready) {
      if (motion < trigger * rearmThresholdRatio) {
        consecutive = 0;
      } else if (consecutive < triggerSamples) {
        consecutive++;
      }

      if (consecutive >= triggerSamples) {
        quietSince = now;
      } else if (consecutive == 0 && !alarmActive(now) &&
                 now - quietSince >= quietMs) {
        ready = true;
      }
      return;
    }

    consecutive = motion >= trigger ? consecutive + 1 : 0;
    if (consecutive >= triggerSamples) {
      ready = false;
      alarmSince = now;
      quietSince = now;
      consecutive = 0;
    }
  }

  bool calibrated() const { return calibrationCount == calibrationSamples; }
  bool armed() const { return calibrated() && ready; }
  bool alarmActive(uint32_t now) const {
    return !ready && now - alarmSince < alarmMs;
  }
  float threshold() const { return trigger; }
  float takePeak() {
    const float value = peak;
    peak = 0.0f;
    return value;
  }

private:
  static constexpr uint16_t calibrationSamples = 150;
  static constexpr float calibrationMotionLimit = 0.045f;
  static constexpr float minimumTrigger = 0.028f;
  static constexpr float noiseMultiplier = 6.0f;
  static constexpr uint8_t triggerSamples = 3;
  static constexpr uint32_t alarmMs = 2500;
  static constexpr uint32_t quietMs = 1500;
  static constexpr float rearmThresholdRatio = 0.7f;

  Acceleration gravity = {};
  uint16_t calibrationCount = 0;
  float noiseSum = 0.0f;
  float trigger = minimumTrigger;
  float peak = 0.0f;
  uint8_t consecutive = 0;
  bool ready = true;
  uint32_t alarmSince = 0;
  uint32_t quietSince = 0;

  static float squaredMagnitude(const Acceleration& a) {
    return a.x * a.x + a.y * a.y + a.z * a.z;
  }

  void trackGravity(const Acceleration& difference, float weight) {
    gravity.x += weight * difference.x;
    gravity.y += weight * difference.y;
    gravity.z += weight * difference.z;
  }

  void calibrate(const Acceleration& sample, const Acceleration& difference,
                 float motion) {
    if (calibrationCount == 0 || motion > calibrationMotionLimit) {
      gravity = sample;
      calibrationCount = 1;
      noiseSum = 0.0f;
      return;
    }

    // Online variance around the three-axis resting acceleration.
    const float previousCount = calibrationCount++;
    trackGravity(difference, 1.0f / calibrationCount);
    noiseSum += motion * motion * previousCount / calibrationCount;
    if (calibrated()) {
      const float noiseRms = sqrtf(noiseSum / (calibrationSamples - 1));
      trigger = fmaxf(minimumTrigger, noiseMultiplier * noiseRms);
    }
  }
};
