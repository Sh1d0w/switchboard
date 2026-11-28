// Client for the chat's control socket (/sb/sock/ctl.sock), served by switchboardd.
import http from "node:http";

export const SOCK_DIR = "/sb/sock";

export interface CtlResponse {
  status: number;
  json: any;
}

export function ctl(method: string, path: string, body?: unknown, signal?: AbortSignal): Promise<CtlResponse> {
  return new Promise((resolve, reject) => {
    const data = body === undefined ? undefined : Buffer.from(JSON.stringify(body));
    const req = http.request(
      {
        socketPath: `${SOCK_DIR}/ctl.sock`,
        path,
        method,
        signal,
        headers: data ? { "content-type": "application/json", "content-length": data.length } : {},
      },
      (res) => {
        const chunks: Buffer[] = [];
        res.on("data", (c: Buffer) => chunks.push(c));
        res.on("end", () => {
          const text = Buffer.concat(chunks).toString("utf8");
          let json: any = null;
          if (text) {
            try {
              json = JSON.parse(text);
            } catch {
              json = { text };
            }
          }
          resolve({ status: res.statusCode ?? 0, json });
        });
        res.on("error", reject);
      },
    );
    req.on("error", reject);
    if (data) req.write(data);
    req.end();
  });
}

export const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));
