export async function nativeCapture(target: string) {
  const executable = Deno.args[0];
  if (!executable) throw new Error(`Pass the path to ${target}`);
  const result = await new Deno.Command(executable, {
    stderr: "inherit",
  }).output();
  if (!result.success) throw new Error(`${target} exited ${result.code}`);
  return JSON.parse(new TextDecoder().decode(result.stdout));
}
