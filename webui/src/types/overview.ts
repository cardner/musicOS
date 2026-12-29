export type ExposureMode = "lan" | "tunnel";
export type StorageState = "ready" | "quiesced";

export interface StorageVolume {
  id: "sd" | "internal";
  label: string;
  mountPath: string;
  fsType: string;
  mounted: boolean;
  writable: boolean;
  totalBytes: number;
  usedBytes: number;
  freeBytes: number;
  trashItems: number;
}

export interface ActiveSyncState {
  active: boolean;
  syncId?: string;
  clientName?: string;
  completedFiles: number;
  totalFiles: number;
  uploadedBytes: number;
  totalBytes: number;
  currentFile?: string;
  rateMBps?: number;
  leaseRemainingSec?: number;
}

export interface ClientCredential {
  id: string;
  name: string;
  kind: "browser" | "agent";
  scopes: string[];
  lastSeen: string;
  current?: boolean;
}

export interface OverviewSnapshot {
  model: string;
  serial: string;
  hostname: string;
  ipAddress: string;
  port: number;
  apiVersion: number;
  mode: ExposureMode;
  highSecurity: boolean;
  storageState: StorageState;
  avahiPublished: boolean;
  library: {
    tracks: number;
    albums: number;
    artists: number;
    playlists: number;
    totalDurationHours: number;
    lastScanLabel: string;
  };
  volumes: StorageVolume[];
  sync: ActiveSyncState;
  lastSyncSummary: string;
  clients: ClientCredential[];
}
