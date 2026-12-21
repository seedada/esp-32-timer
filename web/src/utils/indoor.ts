import type { SensorHardwareState } from '../types/device';

/**
 * 各项可以单独缺测，尤其 AHT20 没有气压。sensor 来自设备，online 允许预览模拟断开。
 * 示例：indoorSnapshot(info.sensor, true)，湿度 0% 仍是有效读数。
 */
export function indoorSnapshot(sensor: SensorHardwareState | undefined, online: boolean) {
  const current = online && sensor?.detected ? sensor : null;
  const humidity = current?.humidityPct ?? null;
  const indoorHumidityPct = humidity !== null && humidity >= 0 && humidity <= 100 ? Math.round(humidity) : null;
  const indoorTempC = current?.temperatureC ?? null;
  const indoorPressureKpa = current?.pressureKpa ?? null;
  return {
    sensorModel: current?.model ?? '',
    sensorValid: indoorTempC !== null || indoorPressureKpa !== null || indoorHumidityPct !== null,
    indoorTempC, indoorHumidityPct, indoorPressureKpa,
  };
}
