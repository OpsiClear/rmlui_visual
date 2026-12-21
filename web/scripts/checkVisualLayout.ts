import {
  base_length,
  field_width,
  resolve_length,
  vector_fits,
} from "../src/theme/generated/designScale.ts";
import { fit_text, text_width } from "../src/theme/generated/fontAdvances.ts";
import {
  card_size,
  metric,
  plan_card,
  projection,
} from "../src/theme/generated/visualLayout.ts";

const native = Deno.args[0];
if (!native) throw new Error("Pass the path to visual_layout_test");
const capture = await new Deno.Command(native, {
  args: ["--capture"],
  stderr: "inherit",
}).output();
if (!capture.success) throw new Error(`Native test exited ${capture.code}`);
const records = JSON.parse(new TextDecoder().decode(capture.stdout));

function replay<A extends unknown[], R>(
  fn: (...args: A) => R,
  cases: [A, unknown][],
  ...fields: (keyof R)[]
) {
  if (!cases?.length) throw new Error(`No native cases for ${fn.name}`);
  for (const [args, expected] of cases) {
    const result = fn(...args);
    const web = fields.length ? fields.map((key) => result[key]) : result;
    if (JSON.stringify(web) !== JSON.stringify(expected)) {
      throw new Error(
        `${fn.name}(${JSON.stringify(args)}) ${fields.join(", ")}: ` +
          `web=${JSON.stringify(web)}, native=${JSON.stringify(expected)}`,
      );
    }
  }
}

replay(text_width, records.text_width);
replay(fit_text, records.fit_text);
replay(base_length, records.base_length);
replay(resolve_length, records.resolve_length);
replay(field_width, records.field_width);
replay(vector_fits, records.vector_fits);
replay(card_size, records.card_size, "width", "height");
replay(metric, records.metric, "label_width", "value_left", "value_width");
replay(
  projection,
  records.projection,
  "title",
  "micro",
  "padding",
  "title_height",
  "line_height",
  "section_gap",
  "level",
);
replay(
  plan_card,
  records.plan_card,
  "show_title",
  "show_subtitle",
  "show_tag",
  "capacity",
  "top",
  "title_height",
  "line_height",
  "section_gap",
);
