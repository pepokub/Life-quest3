// Life Quest web demo. All calculations happen in the C server; this file
// only collects input, calls /api/... and draws the result.

const $ = (sel) => document.querySelector(sel);
const form = $("#plan-form");
const results = $("#results");
let options = null;
let currentProfile = null;

const thb = (v) => Math.round(v).toLocaleString("en-US");
const short = (v) => {
  const a = Math.abs(v);
  if (a >= 1e6) return (v / 1e6).toFixed(a >= 1e7 ? 0 : 1) + "M";
  if (a >= 1e3) return (v / 1e3).toFixed(0) + "k";
  return String(Math.round(v));
};
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const xmlEsc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&apos;" }[c]));

// A small, dependency-free XLSX writer. It stores the OOXML parts without
// compression, which keeps this export portable and easy for Excel to open.
const crcTable = (() => {
  const table = new Uint32Array(256);
  for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; table[n] = c >>> 0; }
  return table;
})();
function crc32(bytes) {
  let c = 0xffffffff;
  for (const byte of bytes) c = crcTable[(c ^ byte) & 255] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function joinBytes(parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0; for (const part of parts) { out.set(part, at); at += part.length; }
  return out;
}
function makeZip(entries) {
  const enc = new TextEncoder(), locals = [], centrals = [];
  let offset = 0;
  for (const [path, contents] of entries) {
    const name = enc.encode(path), data = enc.encode(contents), crc = crc32(data);
    const local = new Uint8Array(30 + name.length + data.length), lv = new DataView(local.buffer);
    lv.setUint32(0, 0x04034b50, true); lv.setUint16(4, 20, true); lv.setUint16(6, 0x0800, true);
    lv.setUint16(8, 0, true); lv.setUint16(12, 0x0021, true); lv.setUint32(14, crc, true); lv.setUint32(18, data.length, true);
    lv.setUint32(22, data.length, true); lv.setUint16(26, name.length, true);
    local.set(name, 30); local.set(data, 30 + name.length); locals.push(local);
    const central = new Uint8Array(46 + name.length), cv = new DataView(central.buffer);
    cv.setUint32(0, 0x02014b50, true); cv.setUint16(4, 20, true); cv.setUint16(6, 20, true);
    cv.setUint16(8, 0x0800, true); cv.setUint16(10, 0, true); cv.setUint16(14, 0x0021, true); cv.setUint32(16, crc, true);
    cv.setUint32(20, data.length, true); cv.setUint32(24, data.length, true);
    cv.setUint16(28, name.length, true); cv.setUint32(42, offset, true); central.set(name, 46);
    centrals.push(central); offset += local.length;
  }
  const centralBytes = joinBytes(centrals), end = new Uint8Array(22), ev = new DataView(end.buffer);
  ev.setUint32(0, 0x06054b50, true); ev.setUint16(8, entries.length, true); ev.setUint16(10, entries.length, true);
  ev.setUint32(12, centralBytes.length, true); ev.setUint32(16, offset, true);
  return joinBytes([...locals, centralBytes, end]);
}
function profileSheetXml(u) {
  const rows = [
    { section: "Personal information" },
    ["User ID", u.user_id, "int"], ["Name", u.name, "text"], ["Age (years)", u.age, "int"], ["Career", u.career, "text"],
    { section: "Retirement plan" },
    ["Retirement age (years)", u.retire_age, "int"], ["Life expectancy (years)", u.life_expectancy, "int"], ["Start work age (years)", u.start_work_age, "int"],
    ["Custom retirement spending (THB/month)", u.retirement_expense, "money"],
    { section: "Money and lifestyle" },
    ["Monthly income (THB)", u.monthly_income, "money"], ["Savings (THB)", u.savings, "money"], ["Debt (THB)", u.debt, "money"],
    ["Monthly expense (THB)", u.monthly_expense, "money"], ["Lifestyle", u.lifestyle, "text"],
    { section: "Savings and benefits" },
    ["Salary raise (%)", u.salary_raise_pct, "pct"], ["Provident fund employee (%)", u.pvd_employee_pct, "pct"],
    ["Provident fund employer (%)", u.pvd_employer_pct, "pct"], ["Social Security member (0/1)", u.sso_member, "int"],
    ["Other pension (THB/month)", u.other_pension, "money"], ["Inheritance goal (THB)", u.inheritance_goal, "money"],
    { section: "Health and investing" },
    ["Health insurance", u.health_insurance, "text"], ["Investment style before retirement", u.invest_before, "text"],
    ["Investment style after retirement", u.invest_after, "text"], ["Expected inflation (%)", u.inflation_pct, "pct"],
    { section: "Record information" }, ["Saved at", u.saved_at, "text"]
  ];
  let row = 1;
  const xmlRows = [`<row r="1" ht="30" customHeight="1"><c r="A1" s="1" t="inlineStr"><is><t>Life Quest Profile</t></is></c></row>`,
    `<row r="2" ht="24" customHeight="1"><c r="A2" s="2" t="inlineStr"><is><t>Field</t></is></c><c r="B2" s="2" t="inlineStr"><is><t>Value</t></is></c></row>`];
  row = 3;
  for (const item of rows) {
    if (item.section) {
      xmlRows.push(`<row r="${row}" ht="23" customHeight="1"><c r="A${row}" s="3" t="inlineStr"><is><t>${xmlEsc(item.section)}</t></is></c><c r="B${row}" s="3" t="inlineStr"><is><t></t></is></c></row>`);
    } else {
      const [, value, type] = item;
      const style = type === "money" ? 6 : type === "pct" ? 7 : type === "int" ? 8 : 5;
      const cell = typeof value === "number"
        ? `<c r="B${row}" s="${style}" t="n"><v>${Number.isFinite(value) ? value : 0}</v></c>`
        : `<c r="B${row}" s="5" t="inlineStr"><is><t>${xmlEsc(value ?? "")}</t></is></c>`;
      xmlRows.push(`<row r="${row}" ht="22" customHeight="1"><c r="A${row}" s="4" t="inlineStr"><is><t>${xmlEsc(item[0])}</t></is></c>${cell}</row>`);
    }
    row++;
    if (item.section) { xmlRows.push(`<row r="${row}" ht="6" customHeight="1"/>`); row++; }
  }
  const last = row - 1;
  return `<?xml version="1.0" encoding="UTF-8" standalone="yes"?><worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><dimension ref="A1:B${last}"/><sheetViews><sheetView workbookViewId="0"><pane ySplit="2" topLeftCell="A3" activePane="bottomLeft" state="frozen"/></sheetView></sheetViews><sheetFormatPr defaultRowHeight="20"/><cols><col min="1" max="1" width="43" customWidth="1"/><col min="2" max="2" width="30" customWidth="1"/></cols><sheetData>${xmlRows.join("")}</sheetData><mergeCells count="1"><mergeCell ref="A1:B1"/></mergeCells><pageMargins left="0.35" right="0.35" top="0.5" bottom="0.5" header="0.2" footer="0.2"/></worksheet>`;
}
function profileXlsx(u) {
  const files = [
    ["[Content_Types].xml", `<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/><Override PartName="/xl/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"/></Types>`],
    ["_rels/.rels", `<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>`],
    ["xl/workbook.xml", `<?xml version="1.0" encoding="UTF-8"?><workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets><sheet name="Profile" sheetId="1" r:id="rId1"/></sheets></workbook>`],
    ["xl/_rels/workbook.xml.rels", `<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/><Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/></Relationships>`],
    ["xl/styles.xml", `<?xml version="1.0" encoding="UTF-8"?><styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><numFmts count="2"><numFmt numFmtId="164" formatCode="#,##0.00"/><numFmt numFmtId="165" formatCode="0.00"/></numFmts><fonts count="3"><font><sz val="11"/><name val="Aptos"/><color rgb="FF263445"/></font><font><b/><sz val="15"/><name val="Aptos Display"/><color rgb="FFFFFFFF"/></font><font><b/><sz val="11"/><name val="Aptos"/><color rgb="FF263445"/></font></fonts><fills count="5"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill><fill><patternFill patternType="solid"><fgColor rgb="FF52657D"/><bgColor indexed="64"/></patternFill></fill><fill><patternFill patternType="solid"><fgColor rgb="FFDCE4EE"/><bgColor indexed="64"/></patternFill></fill><fill><patternFill patternType="solid"><fgColor rgb="FFF2F5F9"/><bgColor indexed="64"/></patternFill></fill></fills><borders count="2"><border><left/><right/><top/><bottom/><diagonal/></border><border><left style="thin"><color rgb="FFD6DEE8"/></left><right style="thin"><color rgb="FFD6DEE8"/></right><top style="thin"><color rgb="FFD6DEE8"/></top><bottom style="thin"><color rgb="FFD6DEE8"/></bottom><diagonal/></border></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs><cellXfs count="9"><xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/><xf numFmtId="0" fontId="1" fillId="2" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="left" vertical="center"/></xf><xf numFmtId="0" fontId="2" fillId="3" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="center" vertical="center"/></xf><xf numFmtId="0" fontId="2" fillId="3" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="left" vertical="center"/></xf><xf numFmtId="0" fontId="0" fillId="0" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="left" vertical="center"/></xf><xf numFmtId="0" fontId="0" fillId="4" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="left" vertical="center"/></xf><xf numFmtId="164" fontId="0" fillId="4" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="right" vertical="center"/></xf><xf numFmtId="165" fontId="0" fillId="4" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="right" vertical="center"/></xf><xf numFmtId="3" fontId="0" fillId="4" borderId="1" xfId="0" applyAlignment="1"><alignment horizontal="right" vertical="center"/></xf></cellXfs><cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles></styleSheet>`],
    ["xl/worksheets/sheet1.xml", profileSheetXml(u)]
  ];
  return makeZip(files);
}
function downloadProfileXlsx(user) {
  const blob = new Blob([profileXlsx(user)], { type: "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet" });
  const name = String(user.name || "user").normalize("NFKD").replace(/[^a-zA-Z0-9_-]+/g, "_").replace(/^_+|_+$/g, "") || "user";
  const suffix = Number(user.user_id) > 0 ? `_${user.user_id}` : "";
  const a = document.createElement("a"); a.href = URL.createObjectURL(blob); a.download = `lifequest_${name}${suffix}.xlsx`; a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
}

// C's CSV reader uses the project's validated field rules (names cannot
// contain commas), so leave these generated values unquoted.
function csvCell(value) { return String(value ?? ""); }
async function xlsxToCsv(file) {
  const bytes = new Uint8Array(await file.arrayBuffer()), view = new DataView(bytes.buffer);
  let end = -1;
  for (let i = bytes.length - 22; i >= Math.max(0, bytes.length - 65557); i--) if (view.getUint32(i, true) === 0x06054b50) { end = i; break; }
  if (end < 0) throw new Error("This Excel file is invalid or unsupported.");
  const count = view.getUint16(end + 10, true), cdOffset = view.getUint32(end + 16, true), decoder = new TextDecoder();
  const entries = new Map(); let p = cdOffset;
  for (let i = 0; i < count; i++) {
    if (view.getUint32(p, true) !== 0x02014b50) throw new Error("This Excel file is invalid.");
    const method = view.getUint16(p + 10, true), csize = view.getUint32(p + 20, true), nlen = view.getUint16(p + 28, true);
    const elen = view.getUint16(p + 30, true), clen = view.getUint16(p + 32, true), local = view.getUint32(p + 42, true);
    const path = decoder.decode(bytes.subarray(p + 46, p + 46 + nlen));
    const ln = view.getUint16(local + 26, true), le = view.getUint16(local + 28, true), start = local + 30 + ln + le;
    entries.set(path, { method, data: bytes.subarray(start, start + csize) }); p += 46 + nlen + elen + clen;
  }
  async function read(path) {
    const item = entries.get(path); if (!item) return "";
    if (item.method === 0) return decoder.decode(item.data);
    if (item.method !== 8 || typeof DecompressionStream === "undefined") throw new Error("This browser cannot open compressed Excel files.");
    const stream = new Blob([item.data]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
    return decoder.decode(await new Response(stream).arrayBuffer());
  }
  const sharedXml = await read("xl/sharedStrings.xml"), shared = [];
  if (sharedXml) {
    const doc = new DOMParser().parseFromString(sharedXml, "application/xml");
    for (const si of doc.getElementsByTagNameNS("*", "si")) shared.push(Array.from(si.getElementsByTagNameNS("*", "t"), t => t.textContent).join(""));
  }
  const sheet = await read("xl/worksheets/sheet1.xml");
  if (!sheet) throw new Error("The Excel workbook has no profile sheet.");
  const doc = new DOMParser().parseFromString(sheet, "application/xml");
  if (doc.querySelector("parsererror")) throw new Error("Could not read the Excel profile sheet.");
  const fields = new Map([
    ["User ID", "user_id"], ["รหัสผู้ใช้", "user_id"], ["Name", "name"], ["ชื่อ", "name"],
    ["Age (years)", "age"], ["อายุ (ปี)", "age"], ["Career", "career"], ["อาชีพ", "career"],
    ["Retirement age (years)", "retire_age"], ["อายุที่วางแผนเกษียณ (ปี)", "retire_age"],
    ["Life expectancy (years)", "life_expectancy"], ["อายุคาดการณ์ (ปี)", "life_expectancy"],
    ["Start work age (years)", "start_work_age"], ["อายุเริ่มทำงาน (ปี)", "start_work_age"],
    ["Monthly income (THB)", "monthly_income"], ["รายได้ต่อเดือน (บาท)", "monthly_income"],
    ["Savings (THB)", "savings"], ["เงินออม (บาท)", "savings"], ["Debt (THB)", "debt"], ["หนี้สิน (บาท)", "debt"],
    ["Monthly expense (THB)", "monthly_expense"], ["ค่าใช้จ่ายต่อเดือน (บาท)", "monthly_expense"],
    ["Lifestyle", "lifestyle"], ["ชื่อ/ระดับไลฟ์สไตล์", "lifestyle"], ["Saved at", "saved_at"], ["วันที่บันทึก", "saved_at"],
    ["Salary raise (%)", "salary_raise_pct"], ["อัตราขึ้นเงินเดือน (%)", "salary_raise_pct"],
    ["Provident fund employee (%)", "pvd_employee_pct"], ["เงินสะสมกองทุนจากพนักงาน (%)", "pvd_employee_pct"],
    ["Provident fund employer (%)", "pvd_employer_pct"], ["เงินสมทบจากนายจ้าง (%)", "pvd_employer_pct"],
    ["Social Security member (0/1)", "sso_member"], ["สมาชิกประกันสังคม", "sso_member"],
    ["Other pension (THB/month)", "other_pension"], ["บำนาญอื่น (บาท/เดือน)", "other_pension"],
    ["Inheritance goal (THB)", "inheritance_goal"], ["เป้าหมายมรดก (บาท)", "inheritance_goal"],
    ["Health insurance", "health_insurance"], ["ประกันสุขภาพ", "health_insurance"],
    ["Investment style before retirement", "invest_before"], ["แนวลงทุนก่อนเกษียณ", "invest_before"],
    ["Investment style after retirement", "invest_after"], ["แนวลงทุนหลังเกษียณ", "invest_after"],
    ["Expected inflation (%)", "inflation_pct"], ["เงินเฟ้อที่คาดการณ์ (%)", "inflation_pct"],
    ["Custom retirement spending (THB/month)", "retirement_expense"], ["ค่าใช้จ่ายหลังเกษียณแบบกำหนดเอง (บาท/เดือน)", "retirement_expense"]
  ]);
  const profile = {};
  for (const row of doc.getElementsByTagNameNS("*", "row")) {
    const cells = {};
    for (const c of row.getElementsByTagNameNS("*", "c")) {
      const ref = c.getAttribute("r") || "", col = ref.match(/^[A-Z]+/)?.[0]; if (!col) continue;
      const v = c.getElementsByTagNameNS("*", "v")[0]; let value = v ? v.textContent : "";
      if (c.getAttribute("t") === "s" && value !== "") value = shared[Number(value)] ?? "";
      else if (c.getAttribute("t") === "inlineStr") value = c.getElementsByTagNameNS("*", "is")[0]?.textContent || "";
      cells[col] = value;
    }
    const key = fields.get(String(cells.A || "").trim());
    if (key) profile[key] = String(cells.B ?? "").trim();
  }
  const order = ["user_id", "name", "age", "retire_age", "life_expectancy", "career", "monthly_income", "savings", "debt", "monthly_expense", "lifestyle", "saved_at", "start_work_age", "salary_raise_pct", "pvd_employee_pct", "pvd_employer_pct", "sso_member", "other_pension", "inheritance_goal", "health_insurance", "invest_before", "invest_after", "inflation_pct", "retirement_expense"];
  const core = order.slice(0, 12);
  if (!core.every(k => profile[k] !== undefined)) throw new Error("The Excel file is missing required profile fields.");
  const selected = order.slice(12, 23).every(k => profile[k] !== undefined)
    ? (profile.retirement_expense !== undefined ? order : order.slice(0, 23)) : core;
  const header = "user_id,name,age,retire_age,life_expectancy,career,monthly_income,savings,debt,monthly_expense,lifestyle,saved_at,start_work_age,salary_raise_pct,pvd_employee_pct,pvd_employer_pct,sso_member,other_pension,inheritance_goal,health_insurance,invest_before,invest_after,inflation_pct,retirement_expense";
  return `${header}\n${selected.map(k => csvCell(profile[k] ?? "")).join(",")}`;
}

async function api(path, body) {
  const res = await fetch(path, body
    ? { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) }
    : undefined);
  let data;
  try { data = await res.json(); } catch { throw new Error("The server sent an unreadable reply."); }
  if (!res.ok) throw new Error(data.error || "Request failed (" + res.status + ")");
  return data;
}

// ---------- form setup ----------

function fillSelect(el, list, selected) {
  el.innerHTML = list.map((o) => `<option value="${o.value}"${o.value === selected ? " selected" : ""}>${esc(o.label)}</option>`).join("");
}

function updateCareerFields() {
  const career = form.career.value;
  form.querySelector(".pvd").hidden = career !== "private";
  form.querySelector(".sso").hidden = career === "government";
  form.sso_member.checked = career === "private";
}

function updateLifestyleFields() {
  const isCustom = form.lifestyle.value === "custom";
  const wrap = $("#custom-expense-wrap");
  wrap.hidden = !isCustom;
  form.elements.retirement_expense.required = isCustom;
}

async function init() {
  try {
    options = await api("/api/options");
  } catch (e) {
    showFormError("Cannot reach the C server. Start it with: ./retire_planner --web");
    return;
  }
  fillSelect($("#career"), options.careers, "private");
  fillSelect($("#health"), options.health, "basic");
  fillSelect($("#invest_before"), options.invest.map((o) => ({ ...o, label: `${o.label} (~${o.return_pct}%/yr)` })), "balanced");
  fillSelect($("#invest_after"), options.invest.map((o) => ({ ...o, label: `${o.label} (~${o.return_pct}%/yr)` })), "conservative");
  $("#lifestyles").innerHTML = options.lifestyles.map((o) => `
    <label><input type="radio" name="lifestyle" value="${o.value}"${o.value === "comfortable" ? " checked" : ""}>
      ${esc(o.label)}<small>${o.monthly ? thb(o.monthly) + " THB/mo" : "your amount"}</small></label>`).join("");
  form.querySelectorAll('input[name="lifestyle"]').forEach((r) =>
    r.addEventListener("change", updateLifestyleFields));
  updateLifestyleFields();
  form.career.addEventListener("change", updateCareerFields);
  updateCareerFields();
}

function showFormError(msg) {
  const el = $("#form-error");
  el.textContent = msg;
  el.hidden = !msg;
}

function collect() {
  const body = {};
  const fields = ["name", "age", "retire_age", "life_expectancy", "career", "monthly_income", "monthly_expense",
    "savings", "debt", "retirement_expense", "start_work_age", "salary_raise_pct", "pvd_employee_pct", "pvd_employer_pct",
    "other_pension", "inheritance_goal", "health_insurance", "invest_before", "invest_after", "inflation_pct"];
  const text = ["name", "career", "health_insurance", "invest_before", "invest_after"];
  form.querySelectorAll("[aria-invalid]").forEach((el) => el.removeAttribute("aria-invalid"));
  for (const f of fields) {
    const el = form.elements[f];
    if (!el || el.closest("[hidden]")) continue;
    const v = el.value.trim();
    if (v === "") {
      if (el.required) {
        el.setAttribute("aria-invalid", "true");
        const label = el.closest("label")?.childNodes[0]?.textContent.trim() || f;
        throw new Error(`${label} is required.`);
      }
      continue;
    }
    if (text.includes(f)) { body[f] = v; continue; }
    const n = Number(v.replace(/,/g, ""));
    if (!Number.isFinite(n) || (el.min !== "" && n < Number(el.min))) {
      el.setAttribute("aria-invalid", "true");
      throw new Error(`${el.parentElement.firstChild.textContent.trim()} must be a number${el.min !== "" ? " of at least " + el.min : ""}.`);
    }
    body[f] = n;
  }
  body.lifestyle = form.lifestyle.value;
  if (body.lifestyle === "custom" && body.retirement_expense === undefined) {
    const el = form.elements.retirement_expense;
    el.setAttribute("aria-invalid", "true");
    throw new Error("Enter custom retirement spending per month.");
  }
  if (form.career.value !== "government") body.sso_member = form.sso_member.checked ? 1 : 0;
  return body;
}

form.addEventListener("submit", async (e) => {
  e.preventDefault();
  showFormError("");
  let body;
  try { body = collect(); } catch (err) { showFormError(err.message); return; }
  const btn = $("#go");
  btn.disabled = true;
  btn.textContent = `Running ${options ? options.defaults.mc_runs : ""} market scenarios...`;
  try {
    const data = await api("/api/plan", body);
    render(data);
  } catch (err) {
    showFormError(err.message);
  } finally {
    btn.disabled = false;
    btn.textContent = "Calculate my plan";
  }
});

// ---------- saved users ----------

async function loadUsers() {
  const ul = $("#users");
  try {
    const data = await api("/api/users");
    if (!data.users.length) {
      ul.innerHTML = `<li class="muted">${data.database_exists ? "No valid users in the file yet." : "No database file yet. Save a plan to create it."}</li>`;
    } else {
      ul.innerHTML = data.users.slice().reverse().map((u) => `
        <li><button type="button" data-id="${u.user_id}">
          <span>#${u.user_id} ${esc(u.name)}</span>
          <span class="meta">${u.age}&rarr;${u.retire_age} &middot; ${esc(u.career)}</span>
        </button></li>`).join("");
    }
    if (data.bad_lines) ul.insertAdjacentHTML("beforeend", `<li class="muted">${data.bad_lines} bad line(s) skipped. See the server window for line numbers.</li>`);
  } catch (err) {
    ul.innerHTML = `<li class="muted">${esc(err.message)}</li>`;
  }
}

$("#refresh").addEventListener("click", loadUsers);

// ---------- import a file exported on another computer ----------
$("#import-file").addEventListener("change", async (e) => {
  const file = e.target.files[0];
  const msg = $("#import-msg");
  e.target.value = "";                         // allow picking the same file again
  if (!file) return;
  const show = (text, bad) => { msg.textContent = text; msg.className = "note" + (bad ? " bad" : ""); msg.hidden = false; };
  if (file.size > 1024 * 1024) { show("That file is larger than 1 MB. Pick a Life Quest .xlsx or .csv export.", true); return; }
  try {
    const isXlsx = file.name.toLowerCase().endsWith(".xlsx");
    const csv = isXlsx ? await xlsxToCsv(file) : await file.text();
    const res = await fetch("/api/import", { method: "POST", headers: { "Content-Type": "text/csv" }, body: csv });
    const data = await res.json();
    const problems = data.errors && data.errors.length ? " " + data.errors.join("; ") + "." : "";
    if (!data.imported) { show(`No valid users found in ${file.name}.${problems}`, true); return; }
    show(`Imported ${data.imported} user(s) from ${file.name} as ${data.ids.map((i) => "#" + i).join(", ")}.${problems}`, data.bad_lines > 0);
    await loadUsers();
    render(await api("/api/plan?id=" + data.ids[0]));
  } catch (err) {
    show("Import failed: " + err.message, true);
  }
});
results.addEventListener("click", async (e) => {
  const button = e.target.closest("button[data-export-profile]");
  if (!button) return;
  button.disabled = true;
  try { if (!currentProfile) throw new Error("Calculate a plan first."); downloadProfileXlsx(currentProfile); }
  catch (err) { alert("Excel export failed: " + err.message); }
  finally { button.disabled = false; }
});
$("#users").addEventListener("click", async (e) => {
  const btn = e.target.closest("button[data-id]");
  if (!btn) return;
  btn.disabled = true;
  try {
    render(await api("/api/plan?id=" + btn.dataset.id));
  } catch (err) {
    showFormError(err.message);
  } finally {
    btn.disabled = false;
  }
});

// ---------- results ----------

function ring(pct) {
  const r = 70, c = 2 * Math.PI * r, p = Math.max(0, Math.min(100, pct));
  const color = p >= 70 ? "var(--accent)" : p >= 40 ? "#c08a3e" : "var(--warn)";
  return `<div class="ring"><svg width="160" height="160" viewBox="0 0 160 160" aria-hidden="true">
      <circle cx="80" cy="80" r="${r}" fill="none" stroke="var(--line)" stroke-width="14"/>
      <circle cx="80" cy="80" r="${r}" fill="none" stroke="${color}" stroke-width="14" stroke-linecap="round"
        stroke-dasharray="${(c * p) / 100} ${c}"/></svg>
    <div class="num"><b>${Math.round(p)}%</b><span>ready</span></div></div>`;
}

const meter = (pct) => `<div class="meter"><i style="width:${Math.max(0, Math.min(100, pct))}%"></i></div>`;

function chart(years, retireAge) {
  const W = 760, H = 280, L = 56, R = 12, T = 12, B = 30;
  const vals = years.flatMap((y) => [y.end_plan, y.end_nothing]);
  let max = Math.max(1, ...vals), min = Math.min(0, ...vals);
  const pad = (max - min) * 0.05; max += pad; if (min < 0) min -= pad;
  const x = (i) => L + (i / Math.max(1, years.length - 1)) * (W - L - R);
  const y = (v) => T + (1 - (v - min) / (max - min)) * (H - T - B);
  const path = (key) => years.map((d, i) => `${i ? "L" : "M"}${x(i).toFixed(1)},${y(d[key]).toFixed(1)}`).join("");
  const ticks = [];
  for (let k = 0; k <= 4; k++) ticks.push(min + ((max - min) * k) / 4);
  const ri = years.findIndex((d) => d.retired);
  const ageStep = years.length > 40 ? 10 : 5;
  return `
    <div class="legend"><span><i style="background:var(--plan)"></i>Following the fixed plan</span>
      <span><i style="background:var(--nothing)"></i>If nothing changes</span><span>(typical market)</span></div>
    <svg viewBox="0 0 ${W} ${H}" role="img" aria-label="Balance by age">
      ${ticks.map((t) => `<line x1="${L}" x2="${W - R}" y1="${y(t)}" y2="${y(t)}" stroke="var(--line)"/>
        <text x="${L - 6}" y="${y(t) + 4}" text-anchor="end" font-size="11" fill="var(--muted)">${short(t)}</text>`).join("")}
      ${min < 0 ? `<line x1="${L}" x2="${W - R}" y1="${y(0)}" y2="${y(0)}" stroke="var(--muted)"/>` : ""}
      ${ri > 0 ? `<line x1="${x(ri)}" x2="${x(ri)}" y1="${T}" y2="${H - B}" stroke="var(--ink)" stroke-dasharray="4 4"/>
        <text x="${x(ri) + 5}" y="${T + 12}" font-size="11" fill="var(--ink)">retire at ${retireAge}</text>` : ""}
      ${years.map((d, i) => d.age % ageStep === 0 ? `<text x="${x(i)}" y="${H - 10}" text-anchor="middle" font-size="11" fill="var(--muted)">${d.age}</text>` : "").join("")}
      <path d="${path("end_nothing")}" fill="none" stroke="var(--nothing)" stroke-width="2.5"/>
      <path d="${path("end_plan")}" fill="none" stroke="var(--plan)" stroke-width="2.5"/>
      <line id="hover-line" y1="${T}" y2="${H - B}" stroke="var(--muted)" visibility="hidden"/>
      <rect id="hover-zone" x="${L}" y="${T}" width="${W - L - R}" height="${H - T - B}" fill="transparent"/>
    </svg>
    <div class="tip" id="chart-tip">Move over the chart to see each year.</div>`;
}

function hookChart(years) {
  const svg = results.querySelector(".chart svg");
  const zone = svg.querySelector("#hover-zone"), line = svg.querySelector("#hover-line"), tip = $("#chart-tip");
  const L = 56, R = 12, W = 760;
  zone.addEventListener("mousemove", (e) => {
    const pt = svg.createSVGPoint(); pt.x = e.clientX; pt.y = e.clientY;
    const p = pt.matrixTransform(svg.getScreenCTM().inverse());
    const i = Math.round(((p.x - L) / (W - L - R)) * (years.length - 1));
    const d = years[Math.max(0, Math.min(years.length - 1, i))];
    const xi = L + (years.indexOf(d) / Math.max(1, years.length - 1)) * (W - L - R);
    line.setAttribute("x1", xi); line.setAttribute("x2", xi); line.setAttribute("visibility", "visible");
    tip.textContent = `Age ${d.age}: plan ${thb(d.end_plan)} THB, no change ${thb(d.end_nothing)} THB` +
      (d.retired ? `, spent ${thb(d.withdrawal)} this year` : `, saved ${thb(d.contribution)} this year`);
  });
  zone.addEventListener("mouseleave", () => line.setAttribute("visibility", "hidden"));
}

function render({ user: u, result: r, saved_id }) {
  currentProfile = u;
  const plans = [
    ["Fixed", r.plan_fixed, r.success_fixed, "Same amount every month"],
    ["Step-up", r.plan_stepup, r.success_stepup, `First year; rises ${u.salary_raise_pct}%/yr with salary`],
    ["90%-safe", r.plan_safe, r.success_safe, "Works in at least 90% of scenarios"],
  ];
  const rows = [
    ["Dream retirement spending, in today's prices", r.living_today, "/mo"],
    [`The same spending at age ${u.retire_age}, after inflation`, r.living_at_retire, "/mo"],
    ["Health cost at retirement", r.health_at_retire, "/mo"],
    r.gov_pension > 0 && ["Government pension", r.gov_pension, "/mo"],
    r.sso_pension > 0 && ["Social Security pension (from 55)", r.sso_pension, "/mo"],
    r.other_pension > 0 && ["Other pension", r.other_pension, "/mo"],
    r.pension_tax > 0 && ["Income tax on pensions", -r.pension_tax, "/mo"],
    r.pension_tax > 0 && u.retire_age < 65 && ["Pension tax from 65 (190k exempt)", -r.pension_tax_65, "/mo"],
    r.pvd_lump > 0 && ["Provident fund lump sum", r.pvd_lump, ""],
    ["Health reserve (see below)", r.illness_reserve, ""],
    r.inheritance_at_end > 0 && ["Inheritance at end of plan", r.inheritance_at_end, ""],
    ["Take-home pay today", r.take_home, "/mo"],
  ].filter(Boolean);

  results.innerHTML = `
    <div class="panel hero">
      ${ring(r.readiness)}
      <div>
        <h2>${esc(u.name)}, rank: ${esc(r.rank_title)}</h2>
        <p>Age ${u.age} &rarr; retire at ${u.retire_age} &rarr; plan to ${u.life_expectancy} &middot; ${esc(u.career)} &middot; ${esc(u.lifestyle)} lifestyle${u.lifestyle === "custom" ? ` (${thb(u.retirement_expense)} THB/mo)` : ""}</p>
        <p>Readiness combines how much of the target you already cover (${Math.round(r.coverage)}%) with the chance that doing nothing still works (${Math.round(r.success_nothing)}%).</p>
        ${saved_id ? `<p class="saved-note">Saved as user #${saved_id}.</p>` :
          u.user_id ? `<p class="saved-note">Loaded user #${u.user_id}.</p>` : ""}
        <div class="actions"><button type="button" class="export-btn" data-export-profile="true">Export to Excel</button>
          <span class="muted">Downloads a formatted .xlsx profile you can import on another computer.</span></div>
      </div>
    </div>

    <div class="cards">
      <div class="card"><div class="q">1. Needed on retirement day</div><div class="v">${thb(r.target_fund)}</div><div class="s">THB at age ${u.retire_age}</div></div>
      <div class="card"><div class="q">2. You'll have if nothing changes</div><div class="v">${thb(r.projected_fund)}</div>
        <div class="s">covers ${Math.round(r.coverage)}% of the target</div>${meter(r.coverage)}</div>
      <div class="card gap"><div class="q">Gap to close</div><div class="v">${thb(r.gap)}</div><div class="s">over ${r.years_to_retire} years</div></div>
    </div>

    <div class="panel">
      <h2>3. How much to save each month</h2>
      <table>
        <thead><tr><th>Plan</th><th>THB / month</th><th>Chance it works</th></tr></thead>
        <tbody>${plans.map(([n, v, s, d]) => `
          <tr${n === "90%-safe" ? ' class="best"' : ""}><td>${n}<div class="muted">${d}</div></td><td>${thb(v)}</td>
            <td>${Math.round(s)}% ${meter(s)}</td></tr>`).join("")}
        </tbody>
      </table>
      <div class="scenario-note ${r.success_nothing < 50 ? "low" : "ok"}" role="status">
        <strong>Doing nothing works in <span>${Math.round(r.success_nothing)}%</span> of simulated markets.</strong>
        <small>Based on ${options ? options.defaults.mc_runs : 2000} market scenarios.</small>
      </div>
    </div>

    <div class="panel chart"><h2>Balance by age</h2>${chart(r.years, u.retire_age)}</div>

    <div class="two">
      <div class="panel breakdown">
        <h2>How the target is built</h2>
        <table><tbody>${rows.map(([n, v, s]) => `<tr><td>${n}</td><td>${thb(v)} THB${s}</td></tr>`).join("")}</tbody></table>
        <p class="muted">Prices rise ${u.inflation_pct}% a year, so ${thb(r.living_today)} THB a month today costs
          ${thb(r.living_at_retire)} THB a month by age ${u.retire_age}.</p>
        <p class="muted">Inflation ${u.inflation_pct}%, medical inflation ${options ? options.defaults.medical_inflation_pct : 5}%,
          investing ${esc(u.invest_before)} before / ${esc(u.invest_after)} after retirement.</p>
      </div>
      <div class="panel">
        <h2>Advice</h2>
        <ol class="advice">${r.tips.slice(0, 3).map((t) => `<li>${esc(t)}</li>`).join("")}</ol>
        ${r.tips.length > 3 ? `<details class="more-advice"><summary>More suggestions (${r.tips.length - 3})</summary>
          <ol class="advice" start="4">${r.tips.slice(3).map((t) => `<li>${esc(t)}</li>`).join("")}</ol>
        </details>` : ""}
      </div>
    </div>

    <div class="panel health">
      <h2>Health reserve: what it covers</h2>
      <p class="muted">Set aside on retirement day for big one-off medical bills. For each event:
        bill at retirement &times; chance it happens &times; the part insurance does not pay
        (${esc(u.health_insurance)} insurance pays ${Math.round(u.insurance_pays_pct)}%).</p>
      <div class="scroll"><table>
        <thead><tr><th>Event</th><th>Bill today</th><th>Bill at ${u.retire_age}</th><th>Chance</th><th>You pay</th><th>Set aside</th></tr></thead>
        <tbody>${r.illness_items.map((it) => `
          <tr><td>${esc(it.name)}<div class="muted">${esc(it.name_th)}</div></td>
            <td class="amount">${thb(it.cost_today)}</td><td class="amount">${thb(it.bill_at_retire)}</td>
            <td>${Math.round(it.chance_pct)}%</td><td>${Math.round(100 - u.insurance_pays_pct)}%</td>
            <td class="amount">${thb(it.reserve)}</td></tr>`).join("")}
          <tr class="best"><td>Total set aside</td><td></td><td></td><td></td><td></td><td class="amount">${thb(r.illness_reserve)}</td></tr>
        </tbody>
      </table></div>
      <p class="muted">Routine care is separate: ${thb(r.health_at_retire)} THB/month at retirement for check-ups, medicine for long-term
        conditions (diabetes, blood pressure) and the insurance premium, rising 5% a year. Bills and chances are planning assumptions, not official statistics.</p>
    </div>

    <details class="panel">
      <summary>Year-by-year table</summary>
      <div class="years"><table>
        <thead><tr><th>Age</th><th>Saved / yr</th><th>Spent / yr</th><th>Balance (plan)</th><th>If no change</th></tr></thead>
        <tbody>${r.years.map((y, i) => `
          <tr${y.retired && i > 0 && !r.years[i - 1].retired ? ' class="retire-start"' : ""}>
            <td>${y.age}</td><td>${y.retired ? "" : thb(y.contribution)}</td><td>${y.retired ? thb(y.withdrawal) : ""}</td>
            <td>${thb(y.end_plan)}</td><td class="${y.end_nothing < 0 ? "neg" : ""}">${thb(y.end_nothing)}</td></tr>`).join("")}
        </tbody></table></div>
    </details>`;
  hookChart(r.years);
  results.scrollIntoView({ behavior: "smooth", block: "start" });
}

init();
