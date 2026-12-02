declare module "await-lock" {
  export default class AwaitLock {
    acquired: boolean;
    acquireAsync(options?: { timeout?: number }): Promise<void>;
    tryAcquire(): boolean;
    release(): void;
  }
}
