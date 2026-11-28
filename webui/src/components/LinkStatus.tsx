import type { CSSProperties } from 'react';
import { LtxLiveStatus } from '../msp/litetxEngine';
import { clamp } from '../lib/util';

interface LinkStatusProps {
  connected: boolean;
  status: LtxLiveStatus | null;
}

/* Signal bars (RSSI / LQ) and battery gauge on the right of the top bar */
export function LinkStatus({ connected, status }: LinkStatusProps) {
  const sigBars = connected && status && status.signalConnected ? status.signalBars : 0;
  const signalClass = sigBars === 0 ? 'state-disconnected' : `state-signal-${sigBars}`;
  const vbatPct = connected && status ? clamp(status.vbatPct, 0, 100) : 0;
  const vbatVolts = connected && status ? (status.vbatMv / 1000).toFixed(1) : '0.0';
  const batteryClass = vbatPct > 60 ? 'high' : vbatPct > 25 ? 'medium' : 'low';
  const charging = connected && !!status?.charging;
  /* Charging, like the radio's LED bar: charged bars (pct / 25) stay on, the rest fill one
   * 400 ms step at a time up to 4 and drop back; full = 4 steady */
  const chgBase = Math.min(4, Math.floor(vbatPct / 25));
  const chgSteps = 5 - chgBase;
  const chgStyle: CSSProperties =
    chgBase >= 4
      ? { width: '28px', animation: 'none' }
      : ({
          '--chg-from': `${chgBase * 7}px`,
          animationDuration: `${chgSteps * 400}ms`,
          animationTimingFunction: `steps(${chgSteps}, jump-none)`,
        } as CSSProperties);

  return (
    <div className="status-right">
      <div className="signal-wrap">
        <div className={`signal-container ${signalClass}`}>
          <div className="signal-bar bar-1" />
          <div className="signal-bar bar-2" />
          <div className="signal-bar bar-3" />
          <div className="signal-bar bar-4" />
          <div className="cross cross-1" />
          <div className="cross cross-2" />
        </div>
        <div className="signal-meta">
          <div>{sigBars > 0 && status ? `${status.uplinkRssiDbm} dBm` : 'No Link'}</div>
          <div style={{ color: '#9ca3af' }}>{sigBars > 0 && status ? `LQ ${status.uplinkLq}%` : '---'}</div>
        </div>
      </div>

      <div className="battery-container" title={charging ? 'Charging (USB power)' : undefined}>
        <div className="battery-outer">
          {charging ? (
            /* Charging: bars fill like the LED bar, with a bolt on top */
            <>
              <div className="battery-inner battery-charging" style={chgStyle} />
              <svg className="battery-bolt" viewBox="0 0 10 16" aria-hidden="true">
                <path d="M6 0 L0 9 H4 L3 16 L10 6 H6 Z" />
              </svg>
            </>
          ) : (
            <div
              className={`battery-inner ${batteryClass}`}
              style={{ width: `${Math.round((vbatPct / 100) * 28)}px` }}
            />
          )}
          <div className="battery-head" />
        </div>
        <span className="battery-num">
          {vbatVolts}V ({vbatPct}%)
        </span>
      </div>
    </div>
  );
}
