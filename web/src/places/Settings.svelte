<script lang="ts">
	import { t } from '../lib/i18n';
</script>

<section aria-labelledby="settings-title" class="card">
	<h2 id="settings-title" tabindex="-1">{t('place.settings')}</h2>
	<p>{t('settings.classic')}</p>
	<p><a href="/">{t('settings.classic_link')}</a></p>
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}
</style>
