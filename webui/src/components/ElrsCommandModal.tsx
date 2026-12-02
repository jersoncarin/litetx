import { LtxElrsField } from '../msp/litetxEngine';
import { isElrsBindCommand } from '../lib/util';

interface ElrsCommandModalProps {
  field: LtxElrsField;
  onConfirm?: () => void;
  onCancel: () => void;
}

/* Modal dialog for ELRS CRSF commands (Bind / WiFi / Confirmable commands) */
export function ElrsCommandModal({ field, onConfirm, onCancel }: ElrsCommandModalProps) {
  const needsConfirm = field.value === 3 && !!onConfirm;
  const statusText = field.rawOptions || (isElrsBindCommand(field) ? 'Binding...' : 'Operating...');
  return (
    <div
      style={{
        position: 'fixed',
        left: 0,
        top: 0,
        width: '100vw',
        height: '100vh',
        background: 'rgba(0,0,0,0.22)',
        display: 'flex',
        alignItems: 'center',
        justifyContent: 'center',
        zIndex: 9999,
      }}
    >
      <div
        style={{
          background: '#fff',
          borderRadius: 16,
          boxShadow: '0 4px 24px rgba(79,140,255,0.22)',
          padding: '36px 48px 30px 48px',
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'center',
          minWidth: 280,
        }}
      >
        <div style={{ fontSize: '1.18em', color: '#3358e0', fontWeight: 'bold', marginBottom: 16 }}>{field.name}</div>
        <div style={{ fontSize: '1.05em', color: '#222', marginBottom: 18, textAlign: 'center' }}>{statusText}</div>
        <div style={{ display: 'flex', gap: 12, marginTop: 6 }}>
          {needsConfirm && (
            <button
              style={{
                background: 'linear-gradient(90deg, #3b82f6 0%, #2563eb 100%)',
                color: '#fff',
                border: 'none',
                borderRadius: 8,
                padding: '10px 28px',
                fontSize: '1.02em',
                fontWeight: 'bold',
                cursor: 'pointer',
              }}
              onClick={onConfirm}
            >
              Confirm
            </button>
          )}
          <button
            style={{
              background: 'linear-gradient(90deg, #e74c3c 0%, #c0392b 100%)',
              color: '#fff',
              border: 'none',
              borderRadius: 8,
              padding: '10px 32px',
              fontSize: '1.02em',
              fontWeight: 'bold',
              cursor: 'pointer',
            }}
            onClick={onCancel}
          >
            Cancel
          </button>
        </div>
      </div>
    </div>
  );
}
