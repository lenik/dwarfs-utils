import { useEffect, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";

type Mode = "archive" | "unarchive" | "convert";

function defaultArchiveOutput(source: string): string {
  return `${source.replace(/\/+$/, "")}.dwarfs`;
}

function parseProgress(line: string): number | null {
  const m = line.match(/==>\s*(\d+)%\s*done/);
  if (!m) return null;
  const pct = Number(m[1]);
  return Number.isFinite(pct) ? Math.min(100, Math.max(0, pct)) : null;
}

function App() {
  const [mode, setMode] = useState<Mode>("archive");
  const [sources, setSources] = useState<string[]>([]);
  const [output, setOutput] = useState("");
  const [level, setLevel] = useState(7);
  const [openViewer, setOpenViewer] = useState(true);
  const [log, setLog] = useState<string[]>([]);
  const [running, setRunning] = useState(false);
  const [exitCode, setExitCode] = useState<number | null>(null);
  const [progress, setProgress] = useState<number | null>(null);
  const [statusText, setStatusText] = useState("");
  const [showProgressDialog, setShowProgressDialog] = useState(false);

  const logEndRef = useRef<HTMLDivElement | null>(null);
  const dialogLogEndRef = useRef<HTMLDivElement | null>(null);
  const autoStartedRef = useRef(false);

  useEffect(() => {
    logEndRef.current?.scrollIntoView({ behavior: "auto" });
    dialogLogEndRef.current?.scrollIntoView({ behavior: "auto" });
  }, [log]);

  async function runJob(
    jobMode: Mode,
    jobSources: string[],
    jobOutput: string,
    jobLevel: number,
    jobOpenViewer: boolean,
  ) {
    setLog([]);
    setExitCode(null);
    setProgress(null);
    setStatusText("Starting…");
    setRunning(true);
    setShowProgressDialog(true);
    try {
      if (jobMode === "archive") {
        await invoke("start_archive", {
          sources: jobSources,
          output: jobOutput,
          compressLevel: jobLevel,
          openViewer: jobOpenViewer,
        });
      } else if (jobMode === "unarchive") {
        await invoke("start_unarchive", {
          image: jobSources[0] ?? "",
          outputDir: jobOutput,
        });
      } else {
        await invoke("start_convert", {
          archive: jobSources[0] ?? "",
          output: jobOutput,
          compressLevel: jobLevel,
          openViewer: jobOpenViewer,
        });
      }
    } catch (e) {
      setLog([String(e)]);
      setStatusText(String(e));
      setRunning(false);
      setExitCode(-1);
    }
  }

  useEffect(() => {
    let unsubs: Array<() => void> = [];
    (async () => {
      unsubs.push(
        await listen<string>("job-line", (ev) => {
          const line = ev.payload;
          setLog((prev) => [...prev, line]);
          const pct = parseProgress(line);
          if (pct !== null) {
            setProgress(pct);
          }
          if (line.trim()) {
            setStatusText(line.trim());
          }
        }),
      );
      unsubs.push(
        await listen<number>("job-done", (ev) => {
          setRunning(false);
          setExitCode(ev.payload);
          if (ev.payload === 0) {
            setProgress(100);
          }
        }),
      );
      unsubs.push(
        await listen<{ mode: string; sources: string[] }>("startup", (ev) => {
          const m = ev.payload.mode;
          if (m === "archive" || m === "unarchive" || m === "convert") setMode(m);
          if (ev.payload.sources?.length) {
            setSources(ev.payload.sources);
            if (m === "archive" && ev.payload.sources.length === 1) {
              setOutput(defaultArchiveOutput(ev.payload.sources[0]));
            }
          }
        }),
      );

      const args = await invoke<string[]>("get_cli_args");
      let m: Mode = "archive";
      let autoStart = false;
      const srcs: string[] = [];
      for (let i = 0; i < args.length; i++) {
        if (args[i] === "--mode" && i + 1 < args.length) {
          const v = args[i + 1];
          if (v === "archive" || v === "unarchive" || v === "convert") m = v;
          i++;
          continue;
        }
        if (args[i].startsWith("--mode=")) {
          const v = args[i].slice("--mode=".length);
          if (v === "archive" || v === "unarchive" || v === "convert") m = v;
          continue;
        }
        if (args[i] === "--auto-start" || args[i] === "--start") {
          autoStart = true;
          continue;
        }
        if (!args[i].startsWith("-")) srcs.push(args[i]);
      }
      setMode(m);
      if (srcs.length) {
        setSources(srcs);
        if (m === "archive" && srcs.length === 1) {
          const out = defaultArchiveOutput(srcs[0]);
          setOutput(out);
          if (autoStart && !autoStartedRef.current) {
            autoStartedRef.current = true;
            void runJob("archive", srcs, out, 7, true);
          }
        }
      }
    })();
    return () => unsubs.forEach((u) => u());
  }, []);

  async function addSources(dirs: boolean) {
    const picked = await invoke<string[]>("pick_sources", { directories: dirs });
    if (picked.length) {
      setSources((prev) => {
        const next = [...prev, ...picked];
        if (mode === "archive" && next.length === 1 && !output) {
          setOutput(defaultArchiveOutput(next[0]));
        }
        return next;
      });
    }
  }

  async function chooseOutput() {
    if (mode === "unarchive") {
      const d = await invoke<string | null>("pick_output_dir");
      if (d) setOutput(d);
    } else {
      const f = await invoke<string | null>("pick_output");
      if (f) setOutput(f);
    }
  }

  function start() {
    void runJob(mode, sources, output, level, openViewer);
  }

  return (
    <div className="flex h-full flex-col">
      <header className="flex items-center gap-3 border-b border-slate-800 bg-slate-950 px-4 py-3">
        <div className="text-lg font-semibold text-amber-300">DwarFS Archiver</div>
        <div className="ml-2 flex gap-1 rounded-md bg-slate-900 p-1">
          {(["archive", "unarchive", "convert"] as Mode[]).map((m) => (
            <button
              key={m}
              type="button"
              onClick={() => setMode(m)}
              className={`rounded px-3 py-1 text-sm capitalize ${
                mode === m ? "bg-amber-600 text-white" : "text-slate-300 hover:bg-slate-800"
              }`}
            >
              {m}
            </button>
          ))}
        </div>
        {(running || exitCode !== null) && !showProgressDialog && (
          <button
            type="button"
            onClick={() => setShowProgressDialog(true)}
            className="ml-auto rounded bg-slate-800 px-3 py-1 text-xs text-amber-300 hover:bg-slate-700"
          >
            {running
              ? `Progress${progress !== null ? ` (${progress}%)` : "…"}`
              : `Last job (Exit ${exitCode})`}
          </button>
        )}
      </header>

      <main className="grid min-h-0 flex-1 grid-rows-[auto_1fr] gap-4 p-4">
        <section className="space-y-3 rounded-lg border border-slate-800 bg-slate-950 p-4">
          <div className="flex flex-wrap gap-2">
            <button
              type="button"
              className="rounded bg-slate-800 px-3 py-1 text-sm hover:bg-slate-700"
              onClick={() => void addSources(true)}
            >
              Add folder…
            </button>
            <button
              type="button"
              className="rounded bg-slate-800 px-3 py-1 text-sm hover:bg-slate-700"
              onClick={() => void addSources(false)}
            >
              Add files…
            </button>
            <button
              type="button"
              className="rounded bg-slate-800 px-3 py-1 text-sm hover:bg-slate-700"
              onClick={() => setSources([])}
            >
              Clear
            </button>
          </div>
          <ul className="max-h-28 overflow-auto rounded border border-slate-800 bg-slate-900 p-2 font-mono text-xs">
            {sources.length === 0 && <li className="text-slate-500">No sources</li>}
            {sources.map((s) => (
              <li key={s}>{s}</li>
            ))}
          </ul>

          <div className="flex flex-wrap items-end gap-3">
            <label className="flex min-w-[16rem] flex-1 flex-col gap-1 text-sm">
              <span className="text-slate-400">
                {mode === "unarchive" ? "Output directory" : "Output image"}
              </span>
              <div className="flex gap-2">
                <input
                  className="flex-1 rounded border border-slate-700 bg-slate-900 px-2 py-1 font-mono text-xs"
                  value={output}
                  onChange={(e) => setOutput(e.target.value)}
                />
                <button
                  type="button"
                  className="rounded bg-slate-800 px-3 py-1 text-sm"
                  onClick={() => void chooseOutput()}
                >
                  Browse…
                </button>
              </div>
            </label>

            {(mode === "archive" || mode === "convert") && (
              <label className="flex flex-col gap-1 text-sm">
                <span className="text-slate-400">Compress level</span>
                <input
                  type="number"
                  min={0}
                  max={9}
                  value={level}
                  onChange={(e) => setLevel(Number(e.target.value))}
                  className="w-20 rounded border border-slate-700 bg-slate-900 px-2 py-1"
                />
              </label>
            )}

            {(mode === "archive" || mode === "convert") && (
              <label className="flex items-center gap-2 text-sm text-slate-300">
                <input
                  type="checkbox"
                  checked={openViewer}
                  onChange={(e) => setOpenViewer(e.target.checked)}
                />
                Open in Viewer when done
              </label>
            )}

            <button
              type="button"
              disabled={running || sources.length === 0 || !output}
              onClick={start}
              className="rounded bg-amber-600 px-4 py-2 text-sm font-medium text-white hover:bg-amber-500 disabled:opacity-40"
            >
              {running ? "Running…" : "Start"}
            </button>
            {exitCode !== null && (
              <span className={exitCode === 0 ? "text-emerald-400" : "text-rose-400"}>
                Exit {exitCode}
              </span>
            )}
          </div>
        </section>

        <pre className="overflow-auto rounded-lg border border-slate-800 bg-slate-950 p-3 font-mono text-xs text-slate-300">
          {log.join("\n") || "Progress and logs appear here."}
          <div ref={logEndRef} />
        </pre>
      </main>

      {showProgressDialog && (
        <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/70 p-6">
          <div className="flex max-h-[85vh] w-full max-w-3xl flex-col gap-3 rounded-xl border border-slate-700 bg-slate-950 p-5 shadow-2xl">
            <div className="flex items-center justify-between gap-4">
              <div>
                <h2 className="text-base font-semibold capitalize text-amber-300">
                  {running
                    ? `${mode === "archive" ? "Archiving" : mode === "unarchive" ? "Extracting" : "Converting"}…`
                    : exitCode === 0
                      ? "Completed"
                      : `Failed (Exit ${exitCode})`}
                </h2>
                <p className="mt-0.5 truncate font-mono text-xs text-slate-400">
                  {sources[0] ?? ""} → {output}
                </p>
              </div>
              <span className="shrink-0 font-mono text-sm font-semibold text-slate-200">
                {progress !== null ? `${progress}%` : running ? "…" : ""}
              </span>
            </div>

            <div className="h-2.5 w-full overflow-hidden rounded-full bg-slate-800">
              {progress !== null ? (
                <div
                  className={`h-full transition-all duration-200 ${
                    exitCode !== null && exitCode !== 0 ? "bg-rose-500" : "bg-amber-500"
                  }`}
                  style={{ width: `${progress}%` }}
                />
              ) : (
                <div className="h-full w-1/3 animate-pulse rounded-full bg-amber-500/80" />
              )}
            </div>

            <div className="truncate rounded bg-slate-900 px-3 py-1.5 font-mono text-xs text-slate-200">
              {statusText || "Preparing…"}
            </div>

            <pre className="min-h-[16rem] flex-1 overflow-auto rounded-lg border border-slate-800 bg-slate-900 p-3 font-mono text-xs text-slate-300">
              {log.join("\n") || "Waiting for output…"}
              <div ref={dialogLogEndRef} />
            </pre>

            <div className="flex justify-end gap-2">
              <button
                type="button"
                onClick={() => setShowProgressDialog(false)}
                className="rounded bg-slate-800 px-4 py-1.5 text-sm text-slate-200 hover:bg-slate-700"
              >
                {running ? "Hide" : "Close"}
              </button>
            </div>
          </div>
        </div>
      )}
    </div>
  );
}

export default App;
