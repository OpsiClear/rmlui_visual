import { assert, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { appMessages, loadAppMessages } from "../app/generated/messages.ts";
import { loadLocale } from "./generated/locales.ts";
import { frameworkSettings } from "./generated/settingsContract.ts";
import { addMessages, capitalize, language, loadLanguage, locales, selectLanguage, t } from "./locale.ts";

function withSystemLanguages(languages: string[], run: () => void) {
  Object.defineProperty(navigator, "languages", { configurable: true, value: languages });
  try {
    run();
  } finally {
    Reflect.deleteProperty(navigator, "languages");
    selectLanguage("en");
  }
}

Deno.test("automatic language takes the first system language that is shipped", () => {
  for (const [languages, expected] of [
    [["de-AT", "fr"], "de"],
    [["sv-SE", "fr-CA", "de"], "fr"],
    [["pt-PT"], "pt-BR"],
    [["en-GB", "de"], "en"],
    [["zh"], "zh-CN"],
    [["zh-SG"], "zh-CN"],
    [["zh-Hans-HK"], "zh-CN"],
    [["zh-TW"], "zh-TW"],
    [["zh-HK"], "zh-TW"],
    [["zh_MO"], "zh-TW"],
    [["zh-Hant-SG"], "zh-TW"],
    [["ZH-tw"], "zh-TW"],
    [["idx", "sv"], "en"],
    [[], "en"],
  ] as [string[], string][]) {
    withSystemLanguages(languages, () => {
      assert(selectLanguage("auto"));
      assertEquals(language(), expected, languages.join());
    });
  }
});

Deno.test("every language choice can be selected, and an unknown one changes nothing", () => {
  try {
    const choices = frameworkSettings.language.choices.filter(({ value }) => value !== "auto");
    assertEquals(choices.map(({ value }) => value) as string[], locales.map(({ locale }) => locale));
    for (const { value, label } of choices) {
      assert(selectLanguage(value));
      assertEquals(language(), value);
      assertEquals(locales.find(({ locale }) => locale === value)!.name, label);
    }
    selectLanguage("de");
    assert(!selectLanguage("sv"));
    assert(!selectLanguage(""));
    assertEquals(language(), "de");
  } finally {
    selectLanguage("en");
  }
});

Deno.test("an application's rows win over the workbench's, and a missing one stays English", () => {
  addMessages({
    languages: ["de", "fr"],
    messages: {
      "Settings": ["Gartenoptionen", null],
      "{count} beds": ["Beete: {count}", "{count} plates-bandes"],
      "noun|Open": ["Offen", null],
      "verb|Open": ["Öffnen", null],
      "Beds": [null, "Plates-bandes"],
    },
  });
  try {
    assertEquals(t("verb|Open"), "Open");
    assertEquals(t("noun|Open"), "Open");
    assertEquals(t("{count} beds", { count: 3 }), "3 beds");
    // Only a lowercase word in front marks a context.
    for (const text of ["Name|Value", "a | b", "x|"]) assertEquals(t(text), text);
    selectLanguage("de");
    assertEquals(t("Settings"), "Gartenoptionen");
    assertEquals(t("verb|Open"), "Öffnen");
    assertEquals(t("noun|Open"), "Offen");
    assertEquals(t("{count} beds", { count: 3 }), "Beete: 3");
    assertEquals(t("Beds"), "Beds");
    // Values are data: they are neither translated nor searched for placeholders.
    assertEquals(t("{count} beds", { count: "{name}", name: "Settings" }), "Beete: {name}");
    assertEquals(t("{missing} of {count} beds", { count: 3 }), "{missing} of 3 beds");
    selectLanguage("fr");
    assertEquals(t("Beds"), "Plates-bandes");
    // The application does not list Japanese.
    selectLanguage("ja");
    assertEquals(t("Beds"), "Beds");
    // A table added later joins the language on screen.
    addMessages({ languages: ["ja"], messages: { "Beds": ["花壇"] } });
    assertEquals(t("Beds"), "花壇");
  } finally {
    selectLanguage("en");
  }
});

const german = (await loadLocale("de"))!;

Deno.test("applications do not carry a text that only the desktop shows", () => {
  assert(!Object.hasOwn(german, "Disable UI Extension"));
});

Deno.test("only the web app carries the texts of its own modules", async () => {
  const source = "Add key at playhead";
  assert(!Object.hasOwn(german, source));
  try {
    await loadLanguage("de");
    assertEquals(t(source), source);
    addMessages(appMessages);
    const appGerman = (await loadAppMessages("de"))!;
    await loadLanguage("de");
    const translation = appGerman[source];
    assert(translation && translation !== source);
    assertEquals(t(source), translation);
    selectLanguage("en");
    selectLanguage("de");
    assertEquals(t(source), translation);
  } finally {
    selectLanguage("en");
  }
});

Deno.test("applications carry the texts of the node graph", () => {
  assert(german["Use the arrow keys to browse nodes."]);
});

Deno.test("capitalize follows the language on screen", () => {
  const cases = [
    ["en", "open file", "Open file"],
    ["en", "in place", "In place"],
    ["en", "", ""],
    ["en", "3 files", "3 files"],
    ["en", '"quoted"', '"quoted"'],
    ["en", "\u{10428} letter", "\u{10400} letter"],
    ["en", "\u{1f331} plant", "\u{1f331} plant"],
    ["fr", "élément", "Élément"],
    ["ru", "жук", "Жук"],
    ["vi", "ở đây", "Ở đây"],
    ["tr", "için", "İçin"],
    ["tr", "ısı", "Isı"],
    ["zh-CN", "设置", "设置"],
  ];
  try {
    for (const [locale, text, expected] of cases) {
      assertEquals(selectLanguage(locale), true);
      assertEquals(capitalize(text), expected, `${locale}: ${text}`);
    }
  } finally {
    selectLanguage("en");
  }
});
