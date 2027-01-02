const assert=require('node:assert/strict')
const html=require('node:fs').readFileSync('Qennel.html','utf8')
const helpers=html.slice(html.indexOf('function displayLabel('),html.indexOf('function node(tag,'))
const {displayLabel,searchLabel}=Function(helpers+';return {displayLabel,searchLabel}')()
for(const label of ['Léopard','Zümrüt','à côté','ジ','München']){
 const file=label.normalize('NFD')
 assert.equal(displayLabel(file),label)
 assert.equal(searchLabel(file),searchLabel(label))
}
assert.equal(searchLabel('Le\u0301opard'),'leopard')
assert.equal(displayLabel(13),13)
