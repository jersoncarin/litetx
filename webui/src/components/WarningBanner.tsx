import {
  LtxLiveStatus,
  WARN_THROTTLE,
  WARN_SWITCH,
  WARN_LOW_BATTERY,
  WARN_RF_LOST,
  beepReasonLabel,
  isAbnormalReset,
  resetReasonLabel,
} from '../msp/litetxEngine';

/* Live radio warnings from the MSP status (startup checks, battery, RF link, Finder, abnormal reset) */
export function WarningBanner({ status }: { status: LtxLiveStatus | null }) {
  const w = status?.warnings ?? 0;
  const finder = !!status?.finderActive;
  const resetCode = status?.resetReason ?? 0;
  const badReset = isAbnormalReset(resetCode);
  if (!w && !finder && !badReset) return null;
  const items: string[] = [];
  if (badReset) items.push(`Last reset: ${resetReasonLabel(resetCode)}`);
  if (w & WARN_THROTTLE) items.push('Throttle not at idle');
  if (w & WARN_SWITCH) items.push('Switch not in its startup position');
  if (w & WARN_LOW_BATTERY) items.push('Low battery');
  if (w & WARN_RF_LOST) items.push('RF link lost');
  if (finder) items.push('ELRS Finder active');
  const held = (w & (WARN_THROTTLE | WARN_SWITCH)) !== 0;
  const beepLabel = status ? beepReasonLabel(status.lastBeepReason) : '';

  return (
    <div
      style={{
        background: '#fef2f2',
        border: '1.5px solid #fca5a5',
        color: '#b91c1c',
        borderRadius: 10,
        padding: '10px 14px',
        marginBottom: 14,
        fontWeight: 600,
      }}
    >
      ⚠ {items.join(' · ')}
      {held && <span style={{ fontWeight: 500 }}> — RF output on hold until this is fixed.</span>}
      {beepLabel && <span style={{ fontWeight: 500, marginLeft: 8, opacity: 0.85 }}>(Last beep: {beepLabel})</span>}
    </div>
  );
}
