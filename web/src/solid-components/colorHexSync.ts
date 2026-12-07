export function getSyncedHexValue(params: {
  isFocused: boolean;
  localHex: string;
  propHex: string;
}) {
  return params.isFocused ? params.localHex : params.propHex;
}
