#include "parse/sexp/SexpHelpIndex.h"

#include "globalincs/utility.h"
#include "parse/sexp.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace sexp {

namespace {

constexpr float NAME_FIELD_WEIGHT = 3.0f;
constexpr float HELP_FIELD_WEIGHT = 1.0f;
constexpr float FUZZY_CONFIDENCE_PER_EDIT = 0.35f; // confidence lost per edit-distance step
constexpr size_t MIN_TOKEN_LENGTH = 2;
constexpr size_t SNIPPET_RADIUS = 60;

const SCP_unordered_set<SCP_string>& stopwords()
{
	static const SCP_unordered_set<SCP_string> words = {
		"a", "an", "the", "of", "to", "in", "on", "for", "and", "or", "is", "are", "this", "that"
	};
	return words;
}

bool isWordChar(char c)
{
	return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

// Length-relative edit-distance threshold for treating a vocabulary word as a typo match.
size_t fuzzyThresholdFor(size_t wordLength)
{
	if (wordLength <= 4)
		return 1;
	if (wordLength <= 8)
		return 2;
	return 3;
}

} // namespace

SCP_vector<SCP_string> SexpHelpIndex::tokenize(const SCP_string& text)
{
	SCP_vector<SCP_string> tokens;
	SCP_string current;

	auto flush = [&]() {
		if (current.length() >= MIN_TOKEN_LENGTH && stopwords().find(current) == stopwords().end())
			tokens.push_back(current);
		current.clear();
	};

	for (char c : text) {
		if (isWordChar(c)) {
			current += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		} else {
			// Word boundary: whitespace, hyphen, underscore, punctuation, etc.
			flush();
		}
	}
	flush();

	return tokens;
}

void SexpHelpIndex::build()
{
	_postings.clear();
	_vocabulary.clear();
	_docs.clear();
	_built = false;

	_docs.resize(Operators.size());

	SCP_unordered_set<SCP_string> seenVocab;

	for (size_t op_index = 0; op_index < Operators.size(); ++op_index) {
		const auto& op = Operators[op_index];

		SexpHelpDoc doc;
		doc.op_index = static_cast<int>(op_index);
		doc.name_text = op.text;

		// Sexp_help is keyed by operator *value*, not vector index (see
		// SexpTreeModel::help(), which is called as help(oper.value)).
		for (const auto& help_entry : Sexp_help) {
			if (help_entry.id == op.value) {
				doc.help_text = help_entry.help;
				break;
			}
		}

		auto indexTokens = [&](const SCP_string& fieldText, bool inName) {
			const auto tokens = tokenize(fieldText);

			SCP_unordered_map<SCP_string, uint16_t> termFreq;
			for (const auto& token : tokens)
				++termFreq[token];

			for (const auto& [token, freq] : termFreq) {
				_postings[token].push_back(Posting{doc.op_index, inName, freq});
				if (seenVocab.insert(token).second)
					_vocabulary.push_back(token);
			}
		};

		indexTokens(doc.name_text, true);
		if (!doc.help_text.empty())
			indexTokens(doc.help_text, false);

		_docs[op_index] = std::move(doc);
	}

	_doc_count = Operators.size();
	_built = true;
}

SCP_string SexpHelpIndex::closestVocabularyWord(const SCP_string& word) const
{
	const size_t threshold = fuzzyThresholdFor(word.length());

	SCP_string best;
	size_t bestCost = threshold + 1; // anything returned must be <= threshold

	for (const auto& candidate : _vocabulary) {
		// Cheap length pre-check before paying for the full edit-distance computation.
		if (candidate.length() > word.length() + threshold || word.length() > candidate.length() + threshold)
			continue;

		const size_t cost = GeneralizedLevenshteinDistance(candidate, word);
		if (cost <= threshold && cost < bestCost) {
			bestCost = cost;
			best = candidate;
			if (bestCost == 0)
				break;
		}
	}

	return best;
}

SCP_vector<SexpHelpSearchResult> SexpHelpIndex::query(const SCP_string& query_text, size_t max_results,
	const SCP_unordered_set<int>* allowed_ops) const
{
	SCP_vector<SexpHelpSearchResult> results;
	if (!_built || _doc_count == 0)
		return results;

	const auto queryTokens = tokenize(query_text);
	if (queryTokens.empty())
		return results;

	// Score per op_index, plus a count of *distinct* query tokens matched per op_index, used
	// below as a coordination bonus so matching more distinct query words outranks repeating one.
	SCP_unordered_map<int, float> scores;
	SCP_unordered_map<int, int> distinctMatches;

	for (const auto& rawToken : queryTokens) {
		SCP_string matchedToken = rawToken;
		float confidence = 1.0f;

		auto it = _postings.find(matchedToken);
		if (it == _postings.end()) {
			// No exact match: fall back to the closest vocabulary word by edit distance.
			const SCP_string fuzzy = closestVocabularyWord(rawToken);
			if (fuzzy.empty())
				continue;

			const size_t editDistance = GeneralizedLevenshteinDistance(fuzzy, rawToken);
			confidence = std::max(0.1f, 1.0f - FUZZY_CONFIDENCE_PER_EDIT * static_cast<float>(editDistance));
			matchedToken = fuzzy;
			it = _postings.find(matchedToken);
			if (it == _postings.end())
				continue;
		}

		const float idf = std::log(static_cast<float>(_doc_count) / static_cast<float>(it->second.size()) + 1.0f);

		SCP_unordered_set<int> docsMatchedByThisToken;
		for (const auto& posting : it->second) {
			if (allowed_ops && allowed_ops->find(posting.op_index) == allowed_ops->end())
				continue;

			const float fieldWeight = posting.in_name ? NAME_FIELD_WEIGHT : HELP_FIELD_WEIGHT;
			// log1p-damp raw term frequency so incidental word repeats can't outweigh matching
			// more of the query's distinct words.
			const float dampedTf = std::log1p(static_cast<float>(posting.term_freq));
			scores[posting.op_index] += fieldWeight * idf * dampedTf * confidence;
			docsMatchedByThisToken.insert(posting.op_index);
		}
		for (int op_index : docsMatchedByThisToken)
			++distinctMatches[op_index];
	}

	const float queryTokenCount = static_cast<float>(queryTokens.size());
	for (auto& [op_index, score] : scores) {
		const float coordination = static_cast<float>(distinctMatches[op_index]) / queryTokenCount;
		score *= coordination;
	}

	results.reserve(scores.size());
	for (const auto& [op_index, score] : scores) {
		const auto& doc = _docs[static_cast<size_t>(op_index)];

		// Build a short snippet: prefer the help text (more informative), fall back to the name.
		SCP_string snippetSource = !doc.help_text.empty() ? doc.help_text : doc.name_text;
		SCP_string snippet;
		if (snippetSource.length() <= SNIPPET_RADIUS * 2) {
			snippet = snippetSource;
		} else {
			// Find the first query token's position so the snippet is centered on a match.
			// Search a lowercased copy since queryTokens are already lowercased (tokenize()),
			// while snippetSource keeps its original case for display; same length, so the
			// position found in the lowercased copy is valid in the original.
			SCP_string lowerSource = snippetSource;
			std::transform(lowerSource.begin(), lowerSource.end(), lowerSource.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });

			size_t pos = SCP_string::npos;
			for (const auto& token : queryTokens) {
				pos = lowerSource.find(token);
				if (pos != SCP_string::npos)
					break;
			}
			if (pos == SCP_string::npos)
				pos = 0;

			const size_t start = (pos > SNIPPET_RADIUS) ? pos - SNIPPET_RADIUS : 0;
			const size_t len = std::min(SNIPPET_RADIUS * 2, snippetSource.length() - start);
			snippet = (start > 0 ? "... " : "") + snippetSource.substr(start, len) +
			          (start + len < snippetSource.length() ? " ..." : "");
		}

		results.push_back(SexpHelpSearchResult{op_index, score, snippet});
	}

	// Break score ties by op_index so row 0 (auto-selected in the UI) is stable rather than
	// depending on unordered_map's iteration order, which can differ by compiler/stdlib.
	std::sort(results.begin(), results.end(), [](const SexpHelpSearchResult& a, const SexpHelpSearchResult& b) {
		if (a.score != b.score)
			return a.score > b.score;
		return a.op_index < b.op_index;
	});

	if (results.size() > max_results)
		results.resize(max_results);

	return results;
}

SexpHelpIndex& sexp_help_index()
{
	static SexpHelpIndex index;
	if (!index.isBuilt())
		index.build();
	return index;
}

} // namespace sexp
