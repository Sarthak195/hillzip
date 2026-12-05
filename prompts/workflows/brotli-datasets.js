export const meta = {
  name: 'brotli-benchmark-datasets',
  description: "Find the corpora brotli's own authors benchmarked on, check each claim against its source and each dataset's availability",
  phases: [
    { title: 'Research', detail: 'four researchers, one per kind of first-party source' },
    { title: 'Verify', detail: 'per dataset: a source check and an availability check' },
    { title: 'Synthesize', detail: 'one table with sources, availability and fair-test notes' },
  ],
}

const CHEAP = { model: 'sonnet', effort: 'medium' }
const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }

const COMMON = `Research task (web). Question: which datasets did brotli's own authors (Google Research Zurich: Jyrki Alakuijala, Evgenii Kliuchnikov, Zoltan Szabadka, Lode Vandevenne, Eugene Kliuchnikov and co-authors) use to benchmark brotli, and is each dataset publicly available today?
Method: use WebSearch and WebFetch. Prefer primary sources: the authors' papers and PDFs, the google/brotli GitHub repository, IETF documents, and Google's own blog posts. For every dataset, quote the exact sentence, table caption or file listing that names it, with the URL where you read it. Say "not found" rather than guessing. If a source is paywalled, say so and look for an open copy (author PDF, research.google, a university mirror). Do not download any file larger than about 5 MB: to check availability, read the download page or the HTTP headers only. Search only for brotli- and compression-related terms. Keep the final answer factual and short.`

const FOUND = {
  type: 'object',
  properties: {
    sources_read: { type: 'array', items: { type: 'string' }, description: 'URLs actually opened' },
    datasets: {
      type: 'array',
      items: {
        type: 'object',
        properties: {
          name: { type: 'string' },
          what: { type: 'string', description: 'contents, file count, total size as stated' },
          used_in: { type: 'string', description: 'which brotli-author publication or artifact, and for what (speed, density, dictionary training, tests)' },
          source_url: { type: 'string' },
          quote: { type: 'string', description: 'verbatim text naming the dataset' },
          public: { type: 'string', enum: ['yes', 'no', 'unclear'] },
          download_url: { type: 'string' },
          notes: { type: 'string' },
        },
        required: ['name', 'used_in', 'source_url', 'quote', 'public'],
      },
    },
    headline_results: { type: 'array', items: { type: 'string' }, description: 'brotli versus other compressors as stated in the source, each with its URL' },
    dictionary_notes: { type: 'string', description: "what the sources say about brotli's built-in static dictionary: size, what it was built from, and its effect on small files" },
    unresolved: { type: 'string' },
  },
  required: ['sources_read', 'datasets', 'unresolved'],
}

const ANGLES = [
  { key: 'study-2015', prompt: 'Your source: the September 2015 study "Comparison of Brotli, Deflate, Zopfli, LZMA, LZHAM and Bzip2 Compression Algorithms" by the brotli authors (a PDF, possibly hosted on gstatic.com or linked from the Google Open Source Blog). Find it, read it fully, and list every corpus it measures (names, file counts, sizes, how files were measured, whether the web corpus is published) and its headline brotli versus LZMA and Zopfli results.' },
  { key: 'tois-paper', prompt: 'Your source: the journal paper "Brotli: A General-Purpose Data Compressor" (ACM Transactions on Information Systems, around 2018-2019) by the brotli authors, plus any conference version. Find an open copy if the ACM page is paywalled. List every corpus its evaluation uses (names, sizes, provenance, whether any web corpus is published) and its headline results against zstd, xz/LZMA and gzip.' },
  { key: 'repo-ietf', prompt: 'Your sources: the google/brotli GitHub repository (README, docs, research/ folder, tests/testdata, any benchmark scripts, and issues or discussions where maintainers say how they benchmark), RFC 7932, and the IETF drafts for shared brotli and large-window brotli. List every dataset or corpus these name for testing, benchmarking or building the static dictionary, and say which are actual files in the repo.' },
  { key: 'blogs-other', prompt: "Your sources: first-party announcements and evaluations: the Google Open Source Blog post introducing brotli (September 2015), Chromium or Chrome posts about shipping brotli, the WOFF2 font-compression evaluation in which brotli was first used, and talks or slides by the brotli authors. List every dataset these name (including any web-content or font corpus), whether it was published, and the headline numbers they give." },
]

phase('Research')
const found = (await parallel(ANGLES.map(a => () =>
  agent(COMMON + '\n\n' + a.prompt, { ...STANDARD, label: `research:${a.key}`, phase: 'Research', schema: FOUND, agentType: 'general-purpose' })
    .then(r => r ? { ...r, angle: a.key } : null)
))).filter(Boolean)
log(`Research returned from ${found.length}/${ANGLES.length} angles`)

// Dedupe datasets across angles by a normalised name (needs all results: a real barrier).
const STOP = new Set(['the', 'corpus', 'dataset', 'data', 'set', 'compression', 'benchmark', 'of', 'a', 'and', 'test', 'files'])
const keyOf = n => n.toLowerCase().replace(/[^a-z0-9]+/g, ' ').split(' ').filter(w => w && !STOP.has(w)).sort().join(' ') || n.toLowerCase()
const groups = new Map()
for (const f of found) for (const d of (f.datasets || [])) {
  const k = keyOf(d.name)
  if (!groups.has(k)) groups.set(k, { key: k, names: new Set(), claims: [] })
  const g = groups.get(k); g.names.add(d.name); g.claims.push({ ...d, angle: f.angle })
}
let items = [...groups.values()].map(g => ({ key: g.key, names: [...g.names], claims: g.claims }))
items.sort((a, b) => b.claims.length - a.claims.length)
const MAXV = 14
if (items.length > MAXV) log(`Verifying the ${MAXV} most-cited of ${items.length} datasets; not verified: ${items.slice(MAXV).map(i => i.names[0]).join('; ')}`)
const toVerify = items.slice(0, MAXV)

const VERDICT = {
  type: 'object',
  properties: {
    dataset: { type: 'string' },
    lens: { type: 'string' },
    verdict: { type: 'string', enum: ['confirmed', 'refuted', 'unclear'] },
    evidence: { type: 'string', description: 'verbatim quote or observed response, with URL' },
    correction: { type: 'string', description: 'what the claims got wrong, if anything' },
    download_url: { type: 'string' },
    size_or_count: { type: 'string' },
  },
  required: ['dataset', 'lens', 'verdict', 'evidence'],
}

phase('Verify')
const verified = await parallel(toVerify.flatMap(it => [
  () => agent(`${COMMON}

You are a skeptical checker. Claim: brotli's own authors used the dataset "${it.names.join('" / "')}" in a brotli benchmark or evaluation. The researchers' claims, with their quotes and URLs:
${JSON.stringify(it.claims, null, 1)}
Open the cited sources yourself and confirm or refute that the quoted text exists there and that it refers to a brotli measurement by the brotli authors (not a third party's). Default to "refuted" if you cannot find the quote, and to "unclear" if the source cannot be opened. Lens: source.`,
    { ...STANDARD, label: `verify-source:${it.names[0].slice(0, 28)}`, phase: 'Verify', schema: VERDICT, agentType: 'general-purpose' })
    .then(v => v ? { ...v, key: it.key } : null),
  () => agent(`${COMMON}

You are a skeptical checker. Dataset: "${it.names.join('" / "')}". The researchers' claims about it:
${JSON.stringify(it.claims, null, 1)}
Lens: availability. Is this exact dataset (the version the brotli authors used) publicly downloadable today? Find the official download location, check that it responds (page or HTTP headers only, no large download), and report its size or file count. If only a similar dataset is available, say exactly how it differs. Default to "unclear" if you cannot confirm. Use verdict "confirmed" for publicly available, "refuted" for not public.`,
    { ...STANDARD, label: `verify-avail:${it.names[0].slice(0, 28)}`, phase: 'Verify', schema: VERDICT, agentType: 'general-purpose' })
    .then(v => v ? { ...v, key: it.key } : null),
]))
const vok = verified.filter(Boolean)
log(`Verification verdicts: ${vok.length}/${toVerify.length * 2}`)

const SYN = {
  type: 'object',
  properties: {
    table: {
      type: 'array',
      items: {
        type: 'object',
        properties: {
          dataset: { type: 'string' }, used_by_brotli_authors_in: { type: 'string' }, source_url: { type: 'string' },
          usage_verdict: { type: 'string' }, public: { type: 'string' }, download_url: { type: 'string' },
          size: { type: 'string' }, we_tested: { type: 'string' }, notes: { type: 'string' },
        },
        required: ['dataset', 'used_by_brotli_authors_in', 'usage_verdict', 'public', 'we_tested'],
      },
    },
    summary: { type: 'string', description: 'at most 8 plain sentences answering the question' },
    fair_test_notes: { type: 'string', description: "what brotli's static dictionary and its web focus mean for a fair comparison, from the sources" },
    fresh_set_candidates: { type: 'string', description: 'which verified public datasets the project has NOT used yet, usable as a never-seen final test set' },
    unresolved: { type: 'string' },
  },
  required: ['table', 'summary', 'fair_test_notes', 'fresh_set_candidates', 'unresolved'],
}

phase('Synthesize')
const synthesis = await agent(`You merge research results into one answer. Question: which datasets did brotli's own authors benchmark brotli on, is each publicly available, and which of them has our compressor project already tested?
Researchers' findings (per source angle):
${JSON.stringify(found, null, 1)}
Skeptical verification verdicts (lens "source": did the brotli authors use it; lens "availability": is it public):
${JSON.stringify(vok, null, 1)}
What the project has already tested on (from the project's own records): training corpus = the full Silesia corpus (12 files). A held-out set: enwik8; the 11 Canterbury corpus files concatenated into one file; the Canterbury large corpus (E.coli, bible.txt, world192.txt); 8 web files the project picked itself (bootstrap.css, d3.js, jquery.js, lodash.js, react-dom.production.min.js, three.module.js, one Wikipedia HTML page, one npm JSON file); a CSV file; an ARM64 compiler binary.
Rules: keep only facts the verification supports; mark a row "unverified" where verifiers disagree with the researchers or could not confirm; merge duplicate names; do not invent URLs, sizes or numbers. In we_tested, say "yes (training)", "yes (held-out)", "partly (how)" or "no".`,
  { ...STANDARD, label: 'synthesize', phase: 'Synthesize', schema: SYN })

return { found, verified: vok, synthesis, notVerified: items.slice(MAXV).map(i => i.names) }
