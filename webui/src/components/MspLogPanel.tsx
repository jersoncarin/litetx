interface MspLogPanelProps {
  mspLog: string[];
}

/* Live MSP Logs (last 25 logged MSP TX/RX frames, newest first). The log box fills the panel
 * down to the bottom of the window (styles: .log-fill / .msp-log-box). */
export function MspLogPanel({ mspLog }: MspLogPanelProps) {
  return (
    <div className="panel-box log-fill">
      <div className="section-header" style={{ marginBottom: 8 }}>
        <span className="comm-title">MSP Logs</span>
      </div>
      <div className="msp-log-box">
        {mspLog.map((line, i) => (
          <div key={i} style={{ marginBottom: 4 }}>
            {line}
          </div>
        ))}
      </div>
    </div>
  );
}
